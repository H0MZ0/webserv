# Hamza — Webserv Part

HTTP/1.1 web server written in C++98. Uses a single `poll()` event loop with
non-blocking sockets — no threads, no blocking I/O.

---

## How to Build & Run

```bash
make                        # build → produces ./webserv
./webserv                   # uses webserv.conf by default
./webserv webserv.conf      # explicit config path
```

---

## Project Structure

```
hamza/
├── include/          Headers (all class declarations)
│   ├── Webserv.hpp   Main server class
│   ├── Client.hpp    Per-connection state machine
│   ├── Server.hpp    One virtual host (from config)
│   ├── Location.hpp  One location block (from config)
│   ├── Config.hpp    Config file parser
│   ├── Request.hpp   Parsed HTTP request
│   ├── Response.hpp  HTTP response builder
│   ├── Router.hpp    Request dispatcher
│   ├── CGI.hpp       CGI fork/exec engine
│   └── Session.hpp   In-memory session store
│
├── core/             TCP + infrastructure
│   ├── Webserv.cpp   poll() event loop, main()
│   ├── Socket.cpp    socket/bind/listen
│   ├── Poller.cpp    buildPollSet, acceptNew
│   ├── Config.cpp    nginx-style config parser
│   ├── Server.cpp    getMatchingLocation()
│   └── Client.cpp    Client constructors
│
├── http/             HTTP protocol
│   ├── RequestParser.cpp  parse raw bytes → Request object
│   ├── Response.cpp       serialize Response → wire bytes
│   ├── ErrorResponse.cpp  build HTML error pages
│   └── Methods.cpp        method validation helpers
│
└── logic/            Request handling
    ├── Router.cpp     dispatch to correct handler
    ├── StaticFile.cpp serve files / directory listing
    ├── AutoIndex.cpp  generate HTML directory listing
    ├── CGI.cpp        fork + execve CGI scripts
    ├── Upload.cpp     save POST body to disk
    └── Session.cpp    cookie-based sessions
```

---

## How Everything Works Together

### 1. Startup — `main()` in `core/Webserv.cpp`

```
main()
  └─ Config::parse("webserv.conf")   → vector<Server>
       └─ Webserv(servers)
            └─ _bindAll()            → creates one TCP socket per server
                 └─ run()            → enters the poll() loop
```

`Config::parse()` reads the config file and produces a `vector<Server>`. Each
`Server` holds a list of `Location` blocks. `Webserv` binds one listen socket
per server, then calls `run()` which never returns.

---

### 2. The poll() Event Loop — `Webserv::run()`

```
loop forever:
  _buildPollSet()     build vector<pollfd> from listen fds + client fds
  poll()              wait for I/O events (1 second timeout)

  for each ready fd:
    if it's a listen fd  → _acceptNew()   accept new TCP connection
    if POLLIN            → _readClient()  read data from client
    if POLLOUT           → _writeClient() send data to client
```

- All sockets are **non-blocking** (`O_NONBLOCK`).
- `poll()` multiplexes every connection in one thread with no blocking.

---

### 3. Accepting a Connection — `_acceptNew()`

```
accept()               get client fd
fcntl(O_NONBLOCK)      make it non-blocking
_clients[fd] = Client(fd)
_fdToSrv[fd]  = srvIdx  remember which Server this client belongs to
```

`_fdToSrv` is used later for virtual host dispatch.

---

### 4. Reading a Request — `_readClient()`

```
recv() into client.readBuf

  STATE_READING_HEADERS:
    look for "\r\n\r\n" in buffer
    if found → parseRequest() → client.request (Request object)
              → switch to STATE_READING_BODY or STATE_REQUEST_READY

  STATE_READING_BODY:
    wait until readBuf has Content-Length bytes
    if chunked → decodeChunked()
    when complete → STATE_REQUEST_READY

  STATE_REQUEST_READY:
    virtual host dispatch (match Host: header to _servers)
    Router::handleRequest(request, matchedServer)
    put response bytes into client.writeBuf
    switch to STATE_WRITING
```

**Body size protection**: if `readBuf` exceeds `client_max_body_size` before
the request is complete, the server immediately sends `413` and closes the
connection.

---

### 5. Virtual Host Dispatch

Multiple `server {}` blocks can share the same port. When a request arrives,
the server reads the `Host:` header and picks the `Server` whose `server_name`
matches:

```
for each server in _servers:
    if server.getPort() == portOf(fd) && server.getServerName() == hostHeader:
        use this server
```

Falls back to the first server on that port if no name matches (default server).

---

### 6. Routing — `Router::handleRequest()`

```
loc = srv.getMatchingLocation(uri)   longest-prefix match

1. method == "BAD"         → 400 Bad Request
2. method not in loc.allowedMethods → 405 (HEAD implied where GET allowed)
3. body > client_max_body_size      → 413
4. loc has redirect                 → 301/302
5. file extension has CGI handler   → runCGI()
6. POST + upload enabled            → handleUpload()
7. default                          → serveStaticFile()
```

`getMatchingLocation()` does longest-prefix matching:
- `GET /cgi-bin/hello.py` matches `/cgi-bin/` before `/`

---

### 7. Static Files — `serveStaticFile()`

```
BUILD path = loc.root + uri

PATH TRAVERSAL CHECK:
  realpath() on both root and path
  if resolved path doesn't start with root → 403

METHOD == DELETE  → unlink(path) → 204
stat(path):
  regular file  → read + serve (HEAD suppresses body, keeps Content-Length)
  directory     → look for index file → autoindex if enabled → 403
  other         → 403
```

Response includes `Last-Modified` (RFC 1123 format) and correct MIME type.

---

### 8. CGI — `Router::runCGI()` + `CGI` class

```
scriptPath  = loc.root + req.scriptPath       e.g. /var/www/cgi-bin/hello.py
interpreter = loc.getCgiInterpreter(".py")    e.g. /usr/bin/python3

CGI cgi;
cgi.setScriptPath(scriptPath);
cgi.setInterpreter(interpreter);
cgi.setRequestBody(req.getBody());
cgi.buildEnvironment(req, srv, loc);   sets all CGI/1.1 env vars
cgi.execute();
```

**Inside `execute()`:**
```
_setupPipes()     creates 3 pipes: stdin / stdout / stderr
fork()
  child:
    dup2 pipes onto fd 0,1,2
    close all inherited fds (3..1023)   ← prevents socket leaks
    execve(interpreter, [interpreter, script], env)
  parent:
    select() loop:
      write POST body → CGI stdin
      read CGI stdout → _rawOutput
      read CGI stderr → print to server stderr
    waitpid() with SIGTERM/SIGKILL fallback if timeout
```

**CGI environment variables set:**
`REQUEST_METHOD`, `QUERY_STRING`, `CONTENT_TYPE`, `CONTENT_LENGTH`,
`SCRIPT_NAME`, `SCRIPT_FILENAME`, `PATH_INFO`, `PATH_TRANSLATED`,
`REQUEST_URI`, `DOCUMENT_ROOT`, `REMOTE_ADDR`, `SERVER_NAME`,
`SERVER_PORT`, `SERVER_PROTOCOL`, `GATEWAY_INTERFACE`, `REDIRECT_STATUS`,
`HTTP_HOST`, `HTTP_COOKIE`, `HTTP_USER_AGENT`, and all other `HTTP_*` headers.

**Parsing CGI output:**
The script outputs headers then blank line then body:
```
Content-Type: text/html
Status: 200

<html>...</html>
```
`_parseOutput()` splits on `\r\n\r\n` (or `\n\n`), parses headers into
`_cgiHeaders`, body into `_responseBody`. `Status:` header sets HTTP status
code; all other CGI headers are forwarded to the client. If no `Content-Type`
header is present, `text/html` is added automatically.

---

### 9. File Upload — `handleUpload()`

```
uploadDir = loc.getUploadDir()    from config: upload_store /var/www/uploads

filename extracted from Content-Disposition header:
  "attachment; filename=\"photo.jpg\"" → "photo.jpg"
  (sanitised: strip ../ and leading slashes)
  if no filename → auto-generate "upload_<timestamp>_<counter>"

write req.getBody() to uploadDir/filename
return 201 Created
```

---

### 10. Sending a Response — `_writeClient()`

```
send() as many bytes as possible from client.writeBuf
if writeBuf is empty:
  state = STATE_DONE
  if shouldClose: _closeClient()   (Connection: close or HTTP/1.0)
```

`Response::toString()` auto-injects:
- `Date: Tue, 04 Mar 2026 10:00:00 GMT`  (RFC 7231 mandatory)
- `Server: webserv/1.0`

---

## Cookie & Session System

### How Cookies Work in HTTP

1. **Server → Client**: server sends `Set-Cookie: SESSID=abc123; Path=/`
2. **Client → Server**: browser sends `Cookie: SESSID=abc123` on every request
3. The server reads the `Cookie:` header to identify the client

### Session Class (`include/Session.hpp` / `logic/Session.cpp`)

The `Session` class is an **in-memory key-value store** keyed by session ID.

```
Session session;

// When a request arrives:
std::string sid = session.startSession(req);
//   startSession() reads the Cookie: header looking for "SESSID=<id>"
//   if found and not expired  → reuses that session
//   if not found or expired   → creates a new session ID (32-char hex)

// Store data in the session:
session.set(sid, "username", "hamza");
session.set(sid, "logged_in", "true");

// Read data from the session:
std::string user = session.get(sid, "username");   // "hamza"

// Destroy on logout:
session.destroy(sid);

// Periodic cleanup of expired sessions:
session.cleanup();
```

**Session lifetime**: 1 hour by default. Each `set()` call refreshes the
expiry. Change with `session.setLifetime(seconds)`.

### Wiring Sessions into a Response

To send the session cookie back to the browser, add `Set-Cookie` to the
response after calling `startSession()`:

```cpp
// In Router::handleRequest() or a CGI script:
Session session;
std::string sid = session.startSession(req);

Response resp(200, "<html>Hello!</html>", "text/html");
resp.addHeader("Set-Cookie", "SESSID=" + sid + "; Path=/; HttpOnly");
```

The browser stores the cookie and sends it on the next request. On the next
call, `startSession()` finds the existing `SESSID` in `Cookie:` and returns
the same session ID — so `session.get(sid, "username")` still returns `"hamza"`.

### Session Flow Diagram

```
First request (no cookie):
  Browser  ──GET /──────────────────────────────▶  Server
  Browser  ◀──200 + Set-Cookie: SESSID=abc123──    Server
                                                    session.startSession() creates new id
                                                    session.set(id, "user", "hamza")

Second request (with cookie):
  Browser  ──GET / + Cookie: SESSID=abc123──▶  Server
  Browser  ◀──200 ──────────────────────────    Server
                                                session.startSession() finds id "abc123"
                                                session.get(id, "user") → "hamza"

Expired / logout:
  session.destroy(id)   data deleted immediately
  session.cleanup()     sweeps all expired sessions (call periodically)
```

### CGI Scripts and Cookies

CGI scripts receive the cookie via the `HTTP_COOKIE` environment variable:

```python
# hello.py
import os

cookie  = os.environ.get("HTTP_COOKIE", "")   # "SESSID=abc123"
method  = os.environ.get("REQUEST_METHOD", "")

print("Content-Type: text/html")
print("Set-Cookie: SESSID=newid; Path=/")
print()
print("<html>Cookie received: " + cookie + "</html>")
```

The `Set-Cookie` header output by the script is forwarded directly to the
client by `Router::runCGI()` — no extra work needed.

---

## Config File Reference (`webserv.conf`)

```nginx
server {
    listen       8080;
    server_name  localhost;
    host         127.0.0.1;

    client_max_body_size 10m;
    error_page 404 /errors/404.html;

    location / {
        root        /var/www/html;
        index       index.html index.htm;
        methods     GET POST;
        autoindex   off;
    }

    location /upload/ {
        root          /var/www;
        methods       POST DELETE;
        upload_enable on;
        upload_store  /var/www/uploads;
    }

    location /cgi-bin/ {
        root    /var/www;
        methods GET POST;
        cgi     .py  /usr/bin/python3;
        cgi     .pl  /usr/bin/perl;
        cgi     .sh  /bin/bash;
    }

    location /old/ {
        return 301 /new/;
    }
}
```

| Directive             | Meaning                                      |
|-----------------------|----------------------------------------------|
| `listen`              | Port to bind                                 |
| `server_name`         | Virtual host name (matched against Host:)    |
| `client_max_body_size`| Max request body (supports k/m/g suffix)     |
| `error_page`          | Custom error page path                       |
| `root`                | Filesystem root for this location            |
| `index`               | Index file names to try for directories      |
| `methods`             | Allowed HTTP methods                         |
| `autoindex`           | Enable directory listing (on/off)            |
| `upload_enable`       | Accept file uploads (on/off)                 |
| `upload_store`        | Directory to save uploaded files             |
| `cgi .ext /path`      | Interpreter for scripts with this extension  |
| `return code url`     | HTTP redirect                                |

---

## Request Lifecycle (Summary)

```
recv() bytes
    │
    ▼
RequestParser::parseRequest()
    │  splits request line + headers + body
    │  decodes chunked encoding if Transfer-Encoding: chunked
    ▼
Client.state = STATE_REQUEST_READY
    │
    ▼
Virtual host dispatch (Host: header → Server)
    │
    ▼
Router::handleRequest(request, server)
    │
    ├─► 400 (BAD method / malformed)
    ├─► 405 (method not allowed)
    ├─► 413 (body too large)
    ├─► 301/302 (redirect)
    ├─► runCGI()         fork + execve interpreter
    ├─► handleUpload()   write body to disk → 201
    └─► serveStaticFile()
            ├─► 403 (path traversal blocked)
            ├─► 204 (DELETE)
            ├─► directory → index / autoindex / 403
            └─► file     → read + MIME + Last-Modified
    │
    ▼
Response::toString()
    │  auto-adds: Date: <RFC1123>  Server: webserv/1.0
    ▼
client.writeBuf  →  send()  →  browser
```
