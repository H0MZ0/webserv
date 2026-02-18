# webserv — Complete Learning Guide

> A non-blocking HTTP/1.1 server written in C++98.  
> This document explains every concept, every file, and every design decision.

---

## Table of Contents

1. [Project Overview](#1-project-overview)
2. [Global Architecture — The Big Picture](#2-global-architecture--the-big-picture)
3. [Folder & File Responsibilities](#3-folder--file-responsibilities)
4. [Class-by-Class Explanation](#4-class-by-class-explanation)
5. [Function-Level Breakdown](#5-function-level-breakdown)
6. [CGI Deep Explanation](#6-cgi-deep-explanation)
7. [Bonus Features](#7-bonus-features)
8. [Core Concepts You Must Understand](#8-core-concepts-you-must-understand)
9. [Mental Model](#9-mental-model)
10. [How to Debug This Server](#10-how-to-debug-this-server)

---

## 1. Project Overview

### What this server does

This project is a **from-scratch HTTP/1.1 web server** written in C++98.  
It accepts TCP connections from browsers and HTTP clients, parses their requests, and sends back responses — just like nginx or Apache does, but built entirely by hand.

It handles:
- Serving static files (HTML, CSS, JS, images, PDFs)
- Executing dynamic scripts via CGI (Python, PHP, Perl, Bash)
- Directory listings (AutoIndex)
- File uploads (multipart/form-data)
- HTTP redirects
- Custom error pages
- Cookie-based session management

### What problems it solves

A normal program handles one thing at a time. A web server must handle **many clients simultaneously** without blocking. This project solves that using a **non-blocking I/O event loop** — instead of waiting for one client to finish, it monitors all connections at once and handles each one only when it has data ready.

### How it compares to nginx/Apache

| Feature | This server | nginx |
|---|---|---|
| Language | C++98 | C |
| I/O model | select/poll (single-threaded) | epoll (event-driven) |
| CGI support | fork + execve | via fastcgi module |
| Config format | nginx-like | nginx |
| Production ready | No (educational) | Yes |

The logic is identical in concept — the difference is scale, robustness, and years of optimization.

---

## 2. Global Architecture — The Big Picture

### One request, start to finish

```
[Browser]
   |
   | TCP connect (SYN/SYN-ACK/ACK)
   v
[Socket] — bind() + listen() on port 8080
   |
   | accept() — creates a new file descriptor for this client
   v
[Client] — stores the raw socket fd + accumulated request buffer
   |
   | Poller (select/poll) monitors ALL client fds at once
   | When fd is readable → read() raw bytes into Client buffer
   v
[RequestParser] — parses raw bytes into structured Request object
   |
   | "GET /cgi-bin/test.py?name=Alice HTTP/1.1\r\nHost: localhost\r\n\r\n"
   v
[Router] — matches URI to a Location block, decides what to do
   |
   |--- Is it a CGI script? (/cgi-bin/*.py, *.php, *.pl)
   |       v
   |    [CGI] — fork() child process, execve() interpreter,
   |           communicate via pipes, collect output
   |
   |--- Is it a directory?
   |       v
   |    Check index files → serve index.html
   |    If autoindex on → [AutoIndex] generates HTML listing
   |
   |--- Is it a static file?
   |       v
   |    [StaticFile] — read file, detect MIME type, return body
   |
   |--- Is it a redirect?
   |       v
   |    Return 301/302 with Location header
   |
   v
[Response] — holds status code, headers, body
   |
   | build() — assembles "HTTP/1.1 200 OK\r\nContent-Type:...\r\n\r\n<body>"
   v
[Poller] — when client fd is writable → write() response bytes back
   v
[Browser] — renders the page
```

### How all components interact

- **Webserv** owns everything. It creates the Server config and starts the event loop.
- **Poller** is the heart — it calls `select()`/`poll()` in a loop, distributing work.
- **Socket** wraps the TCP layer (bind, listen, accept).
- **Client** represents one connected browser. It accumulates incoming bytes until a full request arrives.
- **RequestParser** converts raw bytes → a structured `Request` object.
- **Router** is the decision-maker. It reads the `Request` and produces a `Response`.
- **CGI** is called by Router when the URI maps to a script.
- **SessionManager** is called by Router on every request to manage cookies.
- **Config** reads `webserv.conf` and populates `Server` and `Location` objects.

---

## 3. Folder & File Responsibilities

```
webserv/
├── core/           TCP layer, event loop, server lifecycle
├── http/           HTTP protocol: parsing, response building, methods
├── logic/          Application logic: routing, CGI, sessions, uploads
├── include/        All .hpp headers
└── webserv.conf    Configuration file
```

### `core/` — The Network Layer

| File | Responsibility | Must NOT |
|---|---|---|
| `Socket.cpp` | `socket()`, `bind()`, `listen()`, `accept()` | Parse HTTP |
| `Client.cpp` | Store one connection's fd + read buffer | Make routing decisions |
| `Poller.cpp` | `select()`/`poll()` event loop, read/write scheduling | Know about HTTP meaning |
| `Server.cpp` | Holds config (name, port, locations, error pages) | Handle connections directly |
| `Config.cpp` | Parse `webserv.conf` into Server/Location objects | Serve files |
| `Webserv.cpp` | Bootstrap: create sockets, start poll loop | Know about CGI |

### `http/` — The HTTP Protocol Layer

| File | Responsibility | Must NOT |
|---|---|---|
| `RequestParser.cpp` | Parse raw bytes → `Request` (method, URI, headers, body) | Serve files or run CGI |
| `Response.cpp` | Hold and build the HTTP response string | Decide what content to serve |
| `Methods.cpp` | Handle GET/POST/DELETE method logic | Parse incoming requests |
| `ErrorResponse.cpp` | Generate error pages (custom or default HTML) | Make routing decisions |

### `logic/` — The Application Layer

| File | Responsibility | Must NOT |
|---|---|---|
| `Router.cpp` | Match URI → Location, dispatch to right handler | Parse TCP bytes |
| `CGI.cpp` | fork/exec CGI scripts, collect output via pipes | Parse HTTP headers |
| `Session.cpp` | Cookie-based session store (create/read/expire) | Know about file descriptors |
| `AutoIndex.cpp` | Generate HTML directory listing | Handle TCP connections |
| `StaticFile.cpp` | Read files from disk, detect MIME type | Parse HTTP |
| `Upload.cpp` | Parse multipart/form-data, save files to disk | Generate session IDs |

### `include/` — All headers

Each `.hpp` defines exactly one class. The separation ensures no circular dependencies.

---

## 4. Class-by-Class Explanation

---

### `Request` — One HTTP request

**Single responsibility:** Hold all data parsed from one HTTP request.

**Key members:**
| Member | Why it exists |
|---|---|
| `_method` | "GET", "POST", "DELETE" — determines what action to take |
| `_scriptPath` | The URI path: "/cgi-bin/test.py" |
| `_query` | Everything after `?`: "name=Alice&age=30" |
| `_body` | POST data (form fields, file upload content) |
| `_contentType` | "application/x-www-form-urlencoded" or "multipart/form-data" |
| `_headers` | All HTTP headers as a map: `{"Host": "localhost", "Cookie": "session_id=abc"}` |
| `_clientIP` | Needed for CGI `REMOTE_ADDR` environment variable |
| `_pathInfo` | Extra path after script name: `/cgi-bin/api.cgi/users/123` → `/users/123` |

**Key functions:**
- All getters/setters — `RequestParser` calls setters; everything else calls getters.

---

### `Response` — One HTTP response

**Single responsibility:** Hold and assemble the HTTP response to send back.

**Key members:**
| Member | Why it exists |
|---|---|
| `_statusCode` | 200, 404, 500 etc. |
| `_body` | The actual content (HTML, image bytes, etc.) |
| `_contentType` | Tells browser how to interpret the body |
| `_headers` | Extra headers: `Set-Cookie`, `Location`, `Content-Length` |

**Key functions:**
- `Response(code, body, contentType)` — main constructor used everywhere
- `setHeader(key, val)` — adds `Set-Cookie`, `Location`, etc.
- `build()` — assembles the final string: `"HTTP/1.1 200 OK\r\nContent-Type: text/html\r\nContent-Length: 42\r\n\r\n<html>..."`

---

### `Server` — Server configuration

**Single responsibility:** Hold everything parsed from one `server {}` block in `webserv.conf`.

**Key members:**
| Member | Why it exists |
|---|---|
| `_serverName` | Matches the `Host:` header ("localhost") |
| `_port` | Which port to listen on (8080) |
| `_locations` | List of `Location` objects — the routing table |
| `_errorPages` | Map from `404 → "/custom404.html"` |

---

### `Location` — A route configuration block

**Single responsibility:** Hold configuration for one URI prefix (`/cgi-bin/`, `/upload`, `/`).

**Key members:**
| Member | Why it exists |
|---|---|
| `_path` | URI prefix this block matches: "/cgi-bin/" |
| `_root` | Filesystem directory: "/var/www/html" |
| `_indexFiles` | ["index.html", "index.php"] — tried in order for directories |
| `_allowedMethods` | ["GET", "POST"] — 405 if method not in list |
| `_autoIndex` | If true, generate directory listing |
| `_cgiInterpreters` | `{".py": "/usr/bin/python3", ".php": "/usr/bin/php-cgi"}` |
| `_hasRedirect` / `_redirectCode` / `_redirectUrl` | For `return 301 /new-path;` |
| `_uploadDir` | Where to save uploaded files |
| `_errorPages` | Per-location custom error pages |

**Key function:**
- `getCgiPath(ext)` — returns the interpreter for a file extension, with built-in defaults (`.py`→python3, `.php`→php-cgi, `.pl`→perl, `.sh`→bash)

---

### `Router` — The request dispatcher

**Single responsibility:** Given a `Request`, produce a `Response` by routing to the correct handler.

**Key members:**
| Member | Why it exists |
|---|---|
| `_server` | Reference to config — needed for location list and error pages |

**Key functions** (see Section 5 for deep detail):
- `handleRequest(req)` — the main entry point
- `_matchLocation(uri)` — finds the best-matching Location block
- `_isCGI(uri, loc)` — decides if this is a script request
- `_handleCGI(req, loc)` — runs the CGI pipeline
- `_handleStaticFile(req, loc)` — reads a file from disk
- `_handleDirectory(req, loc, path)` — index file or autoindex
- `_handleRedirect(loc)` — 301/302 response
- `_errorResponse(code, srv)` — builds error page
- `_getMimeType(path)` — maps `.html`→`text/html`, `.jpg`→`image/jpeg`, etc.

---

### `CGI` — Script execution engine

**Single responsibility:** Fork a child process, run a script interpreter, collect its output.

**Key members:**
| Member | Why it exists |
|---|---|
| `_envVars` | All CGI environment variables sent to the script |
| `_scriptPath` | Full filesystem path to the script |
| `_interpreterPath` | Full path to the interpreter (`/usr/bin/python3`) |
| `_body` | POST data to write into the script's stdin |
| `_inputPipe[2]` | Pipe: parent writes POST body → child reads stdin |
| `_outputPipe[2]` | Pipe: child writes stdout → parent reads response |
| `_errorPipe[2]` | Pipe: child writes stderr → parent logs errors |
| `_pid` | Child process ID — needed for `waitpid()` and `kill()` |
| `_timeout` | Maximum seconds to wait for script (default: 30) |
| `_rawOutput` | The full stdout from the script (headers + body) |
| `_parsedHeaders` | CGI response headers after parsing (`Content-Type`, `Status`, `Set-Cookie`) |
| `_parsedBody` | The body after stripping CGI response headers |

---

### `SessionManager` — Cookie session store

**Single responsibility:** Track users across stateless HTTP requests using a server-side map keyed by a cookie value.

**Key members:**
| Member | Why it exists |
|---|---|
| `_sessions` (static map) | Shared across all requests; maps session ID → `SessionData` |
| `_timeout` (static int) | Seconds before an idle session expires (3600 = 1 hour) |

---

## 5. Function-Level Breakdown

---

### `Router::handleRequest(req)`

**Purpose:** Central dispatcher — routes every incoming request to the right handler.

**Input:** `const Request& req`  
**Output:** `Response`

**Logic:**
1. Call `SessionManager::cleanExpired()` — remove stale sessions
2. Read `Cookie:` header → find `session_id` → verify it exists
3. If no valid session → `createSession()` → `isNewSession = true`
4. `_matchLocation(uri)` — find the best Location block
5. Check method allowed → 405 if not
6. Check redirect → return 301/302
7. Check CGI → `_handleCGI()`
8. `stat()` the filesystem path → directory or file
9. Attach `Set-Cookie` header if new session
10. Return response

**Concept:** HTTP request routing, session lifecycle management

---

### `Router::_matchLocation(uri)`

**Purpose:** Find the most specific Location block that matches the URI.

**Input:** URI string (e.g. `/cgi-bin/test.py`)  
**Output:** `const Location*` (NULL if nothing matches)

**Logic:**
- Loop all locations, compare URI prefix
- Track the longest match (most specific wins)
- `/cgi-bin/` beats `/` for URI `/cgi-bin/test.py`

**Concept:** Longest-prefix routing (same algorithm nginx uses)

---

### `Router::_buildFilesystemPath(uri, loc)`

**Purpose:** Translate a URI into a real disk path.

**Input:** `"/files/photo.jpg"`, Location with root `"/var/www/html"`, path `"/files/"`  
**Output:** `"/var/www/html/photo.jpg"`

**Logic:**
- Strip the location prefix from the URI
- Prepend the location root
- Collapse any double slashes

**Concept:** URI-to-filesystem mapping, path normalization

---

### `CGI::execute()`

**Purpose:** Run the entire CGI pipeline and populate `_rawOutput`.

**Input:** (none — uses member state set by setters)  
**Output:** `bool` — true on success

**Logic:**
1. `_setupPipes()` — create 3 pipe pairs
2. `fork()` — split into parent + child
3. Child → `_executeChild()` — redirect fds, `execve()`
4. Parent → `_executeParent()` — write POST body, read output, `waitpid()`
5. `_parseOutput()` — split headers from body

**Concept:** Unix process model, inter-process communication via pipes

---

### `CGI::_executeChild()`

**Purpose:** In the child process, become the CGI interpreter.

**Logic:**
1. `dup2(_inputPipe[0], STDIN_FILENO)` — script reads POST data from stdin
2. `dup2(_outputPipe[1], STDOUT_FILENO)` — script's print/echo goes to pipe
3. `dup2(_errorPipe[1], STDERR_FILENO)` — script's error messages go to pipe
4. Close all 6 original pipe fds (already duplicated, no leaks)
5. `execve(interpreter, [interpreter, script, NULL], env_array)` — replace this process
6. If `execve` returns → it failed → `exit(1)`

**Concept:** `dup2` file descriptor redirection, `execve` process replacement

---

### `CGI::_executeParent()`

**Purpose:** In the parent process, feed input to the script and collect its output.

**Logic:**
1. Close the child-side pipe ends (parent does not use them)
2. Write `_body` to `_inputPipe[1]` (POST data → script's stdin)
3. Close write end of input pipe (sends EOF to script, unblocks it)
4. `_readFromPipe(_outputPipe[0], _timeout)` → stdout into `_rawOutput`
5. `_readFromPipe(_errorPipe[0], _timeout)` → log stderr
6. `waitpid()` loop with `WNOHANG` → reap child, prevent zombie

**Concept:** Pipe I/O, EOF signaling, zombie process prevention

> **Critical detail:** stderr must NOT be mixed into `_rawOutput`. If it were, the `Content-Type: text/html\r\n\r\n` separator that `_parseOutput()` looks for would be corrupted.

---

### `CGI::_readFromPipe(fd, timeoutSec)`

**Purpose:** Read all data from a pipe fd until EOF or timeout.

**Input:** file descriptor, timeout in seconds  
**Output:** full string of everything read

**Logic:**
1. Record `startTime = time(NULL)`
2. Loop:
   - Check if `time(NULL) - startTime > timeout` → throw
   - `select(fd, timeout=1s)` — wait up to 1 second for data
   - `read()` into buffer → append to result
   - `read()` returns 0 → EOF → break
3. Return accumulated result

**Concept:** Non-blocking I/O with `select()`, accumulating chunked reads, timeout handling

---

### `CGI::_parseOutput()`

**Purpose:** Separate CGI response headers from the body.

**Input:** `_rawOutput` is raw script stdout  
**Output:** fills `_parsedHeaders` and `_parsedBody`

**Logic:**
1. Find `\r\n\r\n` (preferred) or `\n\n` (fallback) separator
2. Everything before = header section
3. Everything after = `_parsedBody`
4. Parse header section line by line:
   - Find `:` — split into key and value
   - Trim leading whitespace from value
   - Store in `_parsedHeaders`

**Concept:** HTTP header parsing, CGI/1.1 output format

---

### `CGI::buildEnvironment(req, srv, loc)`

**Purpose:** Populate `_envVars` with all CGI/1.1 required meta-variables.

**Logic:**
- Fixed variables: `GATEWAY_INTERFACE=CGI/1.1`, `SERVER_SOFTWARE=webserv/1.0`, etc.
- From `Server`: `SERVER_NAME`, `SERVER_PORT`
- From `Request`: `REQUEST_METHOD`, `QUERY_STRING`, `CONTENT_TYPE`, `CONTENT_LENGTH`, `REMOTE_ADDR`, `SCRIPT_NAME`, `PATH_INFO`
- From `Location`: `SCRIPT_FILENAME = root + scriptPath`
- HTTP headers → `HTTP_*`: loop all request headers, uppercase, dashes→underscores
  - `"User-Agent: Mozilla"` → `HTTP_USER_AGENT=Mozilla`
  - `"Cookie: session_id=abc"` → `HTTP_COOKIE=session_id=abc`

**Concept:** CGI/1.1 protocol specification (RFC 3875)

---

### `SessionManager::_generateId()`

**Purpose:** Create a unique, unpredictable 32-character hex session ID.

**Logic:**
1. Combine `time(NULL)` + `getpid()` + `rand()` + static counter
2. XOR and bit-shift to mix entropy
3. Format as 32 hex characters

**Why 32 chars?** Long enough to be practically unguessable via brute force.

**Concept:** Session token generation, entropy mixing

---

### `SessionManager::cleanExpired()`

**Purpose:** Remove sessions idle longer than `_timeout` seconds.

**Logic:**
- Iterate the `_sessions` map
- For each entry: if `now - lastAccess > _timeout` → erase
- C++98 safe: advance iterator before calling `erase()` (C++98 `map::erase` returns `void`)

**Concept:** Server-side session expiry, C++98 iterator invalidation rules

---

### `SessionManager::parseCookie(header, name)`

**Purpose:** Extract a specific cookie value from a `Cookie:` header string.

**Input:** `"session_id=abc123; user=john"`, `"session_id"`  
**Output:** `"abc123"`

**Logic:**
1. Split by `;`
2. For each token: trim whitespace, split on `=`
3. If left side matches `name` → return right side
4. Return `""` if not found

**Concept:** HTTP Cookie header format (RFC 6265)

---

## 6. CGI Deep Explanation

### What CGI is

CGI (Common Gateway Interface) is a standard that lets a web server run an **external program** and use its output as the HTTP response. The server is the middleman between the browser and your script.

```
Browser → Server → [Script runs] → Server → Browser
```

Without CGI, a server can only serve static files. With CGI, a Python/PHP/Perl script can generate dynamic HTML, read a database, process forms, etc.

### How CGI works in general

1. Browser sends `GET /cgi-bin/hello.py HTTP/1.1`
2. Server identifies this as a CGI script (by path or extension)
3. Server sets environment variables describing the request
4. Server forks a child process and runs the interpreter
5. Script reads request data from `stdin` (for POST) and env vars
6. Script writes its response to `stdout`: first headers, then body
7. Server reads that output and forwards it to the browser

### How THIS project implements it

```
Router::_handleCGI(req, loc)
    │
    ├─ find interpreter for extension: .py → /usr/bin/python3
    ├─ create CGI object
    ├─ cgi.setScriptPath(root + "/" + scriptName)
    ├─ cgi.setInterpreter("/usr/bin/python3")
    ├─ cgi.setRequestBody(req.getBody())    ← POST data
    ├─ cgi.buildEnvironment(req, srv, loc)  ← all meta-variables
    └─ cgi.execute()
            │
            ├─ _setupPipes()     ← 3 x pipe()
            ├─ fork()
            │     │
            │     ├─ child: _executeChild()
            │     │         ├─ dup2(inputPipe[0],  STDIN)   ← reads POST body
            │     │         ├─ dup2(outputPipe[1], STDOUT)  ← writes response
            │     │         ├─ dup2(errorPipe[1],  STDERR)  ← writes errors
            │     │         ├─ close all pipe fds
            │     │         └─ execve("/usr/bin/python3", ["python3", "script.py"], env)
            │     │
            │     └─ parent: _executeParent()
            │               ├─ close child-side fds
            │               ├─ write POST body to inputPipe[1]
            │               ├─ close inputPipe[1]  ← sends EOF to script
            │               ├─ _readFromPipe(outputPipe[0]) → _rawOutput
            │               ├─ _readFromPipe(errorPipe[0])  → log stderr
            │               └─ waitpid() loop → reap child
            │
            └─ _parseOutput()
                      ├─ find \r\n\r\n separator
                      ├─ _parsedHeaders = headers before separator
                      └─ _parsedBody    = everything after separator

    Back in Router:
    ├─ read _parsedHeaders["Status"]       → HTTP status code
    ├─ read _parsedHeaders["Content-Type"] → content type
    ├─ forward all other headers           → Set-Cookie, etc.
    └─ return Response(statusCode, _parsedBody, contentType)
```

### Environment variables

A CGI script sees the request through environment variables, not function arguments.

| Variable | Value | Source |
|---|---|---|
| `GATEWAY_INTERFACE` | `CGI/1.1` | Fixed |
| `REQUEST_METHOD` | `GET` or `POST` | `req.getMethod()` |
| `QUERY_STRING` | `name=Alice&age=30` | `req.getQuery()` |
| `CONTENT_TYPE` | `application/x-www-form-urlencoded` | `req.getContentType()` |
| `CONTENT_LENGTH` | `42` | `req.getBody().size()` |
| `SCRIPT_NAME` | `/cgi-bin/test.py` | `req.getScriptPath()` |
| `PATH_INFO` | `/extra/path` | `req.getPathInfo()` |
| `REMOTE_ADDR` | `127.0.0.1` | `req.getClientIP()` |
| `SERVER_NAME` | `localhost` | `srv.getServerName()` |
| `SERVER_PORT` | `8080` | `srv.getPort()` |
| `HTTP_COOKIE` | `session_id=abc123` | request headers |
| `HTTP_USER_AGENT` | `Mozilla/5.0` | request headers |

All HTTP request headers become `HTTP_*` variables: lowercase name → uppercase, dashes → underscores.

### What a CGI script must output

```
Content-Type: text/html\r\n
Status: 200 OK\r\n
Set-Cookie: user=alice\r\n
\r\n
<html><body>Hello Alice!</body></html>
```

- Headers first, blank line, then body — exactly like an HTTP response
- The `Status:` header sets the HTTP status code (default: 200)
- `Content-Type:` is mandatory — browser won't render without it

### Where bugs usually happen

| Bug | Cause | Fix |
|---|---|---|
| CGI output is raw (headers visible in browser) | `_parseOutput()` not called or broken | Check `\r\n\r\n` detection |
| POST data not received by script | `inputPipe[1]` not closed after writing | Always `close(inputPipe[1])` after `write()` |
| Script hangs forever | No timeout in `select()` loop | Use `_timeout` in `_readFromPipe()` |
| Zombie processes | `waitpid()` never called | Always `waitpid()` after child process |
| PHP returns empty | Using `php` CLI instead of `php-cgi` | Set interpreter to `/usr/bin/php-cgi` |
| Pipe deadlock | Parent and child both blocking on write | Close unused pipe ends immediately |
| stderr corrupts output | Mixing stderr into `_rawOutput` | Keep `_rawOutput = stdout only` |
| `execve` fails silently | Wrong path or permissions | `access(interpreter, X_OK)` before fork |

---

## 7. Bonus Features

### Multiple CGI Interpreters

**Problem it solves:** Different script types need different programs to run them.  
A `.py` file needs Python, a `.php` file needs PHP-CGI, a `.pl` file needs Perl.

**How it integrates:**
- `Location` stores a `_cgiInterpreters` map: `{".py": "/usr/bin/python3"}`
- `Router::_getInterpreter(scriptPath, loc)` extracts the extension, looks it up
- Built-in defaults exist in `Location::getCgiPath()` so config is optional
- The interpreter path is validated before forking

**Core concept:** File extension → interpreter mapping, configurable per location block

---

### Cookie-Based Sessions

**Problem it solves:** HTTP is stateless — each request is independent. Sessions let the server remember a user across multiple requests (login state, shopping cart, preferences).

**How it integrates:**
```
Request arrives
    │
    Router reads Cookie: header
    SessionManager::parseCookie("session_id=abc123") → "abc123"
    SessionManager::sessionExists("abc123") → true/false
    │
    If false → createSession() → new 32-char ID
    │
    [handle request normally]
    │
    If new session → resp.setHeader("Set-Cookie", "session_id=xxx; Max-Age=3600; Path=/; HttpOnly")
    │
    Response sent to browser
    Browser stores cookie, sends it back on next request
```

**Core concept:** HTTP `Cookie`/`Set-Cookie` header pair, server-side session dictionary, token-based identity

**Why `HttpOnly`?** Prevents JavaScript (`document.cookie`) from reading the session ID. Protects against XSS attacks that try to steal sessions.

**Why `Max-Age=3600`?** Browser deletes the cookie after 1 hour of inactivity. Server also expires sessions after 3600s via `cleanExpired()`.

---

### AutoIndex (Directory Listing)

**Problem it solves:** When a browser requests a directory and no index file exists, instead of returning 403, show a clickable list of files.

**How it integrates:**
- `Router::_handleDirectory()` first tries each `indexFiles` entry
- If none found and `loc.isAutoIndexEnabled()` → generate HTML listing
- Uses `opendir()`/`readdir()` to list entries, `stat()` for size and timestamps

**Core concept:** POSIX directory traversal, dynamic HTML generation

---

### Redirects

**Problem it solves:** A URL has moved. Tell browsers to go to the new location automatically.

**How it integrates:**
- Config: `return 301 /new-path;` → sets `Location._hasRedirect`, `_redirectCode`, `_redirectUrl`
- `Router::handleRequest()` checks `loc->hasRedirect()` early, before any file lookup
- Returns `Response(301, "", "text/html")` with `Location: /new-path` header

**Redirect codes:**
- `301` — Permanent. Browser caches it forever.
- `302` — Temporary. Browser checks every time.
- `307` — Temporary, method preserved (POST stays POST).

---

### Custom Error Pages

**Problem it solves:** Default error pages are ugly. Let the config specify custom HTML files for 404, 500, etc.

**How it integrates:**
- `Server` stores `_errorPages` map: `{404 → "/var/www/html/404.html"}`
- `Router::_errorResponse(code, srv)` checks `srv.getErrorPage(code)` first
- If file exists → read it and return its content
- If not → return built-in default HTML

---

## 8. Core Concepts You Must Understand

---

### HTTP Protocol

HTTP is a **text-based request/response protocol** over TCP.

**Request format:**
```
GET /index.html HTTP/1.1\r\n
Host: localhost\r\n
Cookie: session_id=abc\r\n
\r\n
```

**Response format:**
```
HTTP/1.1 200 OK\r\n
Content-Type: text/html\r\n
Content-Length: 42\r\n
Set-Cookie: session_id=xyz; HttpOnly\r\n
\r\n
<html><body>Hello</body></html>
```

**In this code:** `RequestParser` reads the request. `Response::build()` assembles exactly this format.

---

### TCP Sockets

A socket is a **file descriptor** representing one end of a network connection.

```
socket()     → create endpoint
bind()       → attach to IP:port
listen()     → mark as server (accept queue)
accept()     → new fd for each connecting client
read(fd)     → receive bytes
write(fd)    → send bytes
close(fd)    → disconnect
```

**In this code:** `Socket.cpp` owns `socket()`/`bind()`/`listen()`/`accept()`. `Client.cpp` owns the per-connection fd.

---

### poll/select — Non-Blocking Event Loop

`select()` and `poll()` let you **monitor many file descriptors at once** and return only when one is ready.

```c
// Watch 100 client fds
fd_set readfds;
FD_ZERO(&readfds);
for each client: FD_SET(client.fd, &readfds);

select(maxfd + 1, &readfds, &writefds, NULL, NULL);

// After select returns:
for each client:
    if FD_ISSET(client.fd, &readfds): read from this client
    if FD_ISSET(client.fd, &writefds): write to this client
```

**In this code:** `Poller.cpp` runs this loop. Without it, the server would block on `read()` for one client and ignore all others.

---

### Non-Blocking I/O

By default, `read()` blocks until data arrives. Setting `O_NONBLOCK` makes it return immediately with `EAGAIN` if no data is ready.

```c
fcntl(fd, F_SETFL, O_NONBLOCK);
```

**In this code:** CGI output pipe read ends are set non-blocking. `_readFromPipe()` uses `select()` to wait up to 1 second at a time, checking the overall timeout.

---

### File Descriptors

In Unix, **everything is a file descriptor**: files, sockets, pipes, stdin, stdout, stderr are all just integers.

```
0 = stdin
1 = stdout
2 = stderr
3 = listening socket
4 = client connection
5 = pipe read end
6 = pipe write end
```

**In this code:** `dup2()` in `_executeChild()` replaces fd 0/1/2 with pipe fds — so when the script `print()`s to stdout, it actually writes to `_outputPipe[1]`.

---

### Process Management (fork/exec/wait)

- `fork()` — creates an exact copy of the current process. Returns 0 in child, child PID in parent.
- `execve()` — replaces the current process image with a new program. Does not return on success.
- `waitpid()` — parent reaps the child's exit status. Without this, child becomes a **zombie** (entry in process table, no memory freed).

```
Server process
    │
    fork()
    ├── Child (pid=0):   execve("/usr/bin/python3", ...) → becomes Python
    └── Parent (pid>0):  waitpid(child_pid) → reaps child after it exits
```

**In this code:** `CGI::execute()` orchestrates this. `_executeChild()` is the child path. `_executeParent()` is the parent path. `WNOHANG` in `waitpid()` lets the parent check without blocking.

---

### Environment Variables

The `execve()` call accepts an `envp` array — `NULL`-terminated list of `"KEY=VALUE"` strings. These become the environment the child process sees via `getenv()`.

```c
char* env[] = {
    "REQUEST_METHOD=GET",
    "QUERY_STRING=name=Alice",
    "HTTP_COOKIE=session_id=abc",
    NULL
};
execve("/usr/bin/python3", args, env);
```

**In this code:** `CGI::_envToArray()` converts `_envVars` (a `std::map`) into this `char**` format. `_freeEnvArray()` deletes it after `execve()` (or if it fails).

---

### Path Resolution & Security

A malicious client could request `/cgi-bin/../../../etc/passwd` to read system files.

Safe path building requires:
1. Strip the location prefix from the URI
2. Prepend the location root
3. Never allow `..` to escape the root directory
4. Use `realpath()` or manually reject `../` sequences in uploaded filenames

**In this code:** `_buildFilesystemPath()` strips the prefix and prepends root. Upload filenames are sanitized by extracting only the basename (Strip any `../`).

---

## 9. Mental Model

### Think of it as a Post Office

```
[Post Office Building] = Webserv (the whole server)

[Mailboxes at the door] = Sockets (one per port)
    Each mailbox has an address (IP:port)
    People (clients) drop letters (requests) in

[Receptionist] = Poller
    Checks ALL mailboxes every few milliseconds
    "Any new mail? Any letters to send back?"
    Does NOT read the letters — just knows they arrived

[Mail Sorter] = RequestParser
    Opens the letter, reads it
    Stamps it with metadata (method, URI, headers)

[Director] = Router
    "This letter is for /cgi-bin/ → send to the CGI department"
    "This letter is for /files/   → go to the filing room"
    "This letter is for /old-url  → tell them to go to /new-url"

[CGI Department] = CGI class
    Hires a contractor (fork) to handle special requests
    Gives the contractor all the information (env vars)
    Contractor does their work and hands back a memo (pipe output)
    Director forwards the memo as the reply

[Session Desk] = SessionManager
    Gives each new visitor a badge (session_id cookie)
    Remembers each visitor's preferences for 1 hour
    Throws away badges of people who haven't visited in a while

[Reply Department] = Response
    Writes the official response letter
    "HTTP/1.1 200 OK, here is your content"
    Drops it in the outgoing mailbox

[Receptionist again] = Poller
    Detects the outgoing mailbox has mail
    write()s it to the client socket
```

### How data moves

```
Raw TCP bytes
    → Client buffer (accumulate until full request)
    → RequestParser (structured Request object)
    → Router (decision + handler)
    → CGI/StaticFile/AutoIndex (generates content)
    → Response object (headers + body)
    → Response::build() (raw HTTP string)
    → write() to client socket
    → Raw TCP bytes sent to browser
```

### How control flow differs from normal programs

A normal program:
```
while true:
    request = read()    ← BLOCKS here until data arrives
    response = handle(request)
    write(response)     ← BLOCKS here until write completes
```
Only one client at a time. Others wait.

This server:
```
while true:
    ready_fds = select(all_fds)    ← waits for ANY fd
    for each ready fd:
        if readable: read a chunk (never blocks — data is ready)
        if writable: write a chunk (never blocks — buffer has space)
        if new connection: accept() it, add to fd set
```
Many clients simultaneously. No one waits for anyone else.

---

## 10. How to Debug This Server

### Where to put logs

Always log with timestamps and the client fd:

```cpp
std::cerr << "[Request] fd=" << clientFd
          << " method=" << req.getMethod()
          << " uri=" << req.getScriptPath() << std::endl;

std::cerr << "[Response] fd=" << clientFd
          << " status=" << resp.getStatusCode() << std::endl;

std::cerr << "[CGI] script=" << _scriptPath
          << " interpreter=" << _interpreterPath << std::endl;
```

### How to trace one request

```bash
# 1. Start the server
./webserv webserv.conf

# 2. Send a test request
curl -v http://localhost:8080/index.html

# 3. For CGI
curl -v http://localhost:8080/cgi-bin/test.py

# 4. For POST
curl -v -X POST -d "name=Alice" http://localhost:8080/cgi-bin/form.py

# 5. For sessions
curl -v -c cookies.txt http://localhost:8080/cgi-bin/session.py  # first visit
curl -v -b cookies.txt http://localhost:8080/cgi-bin/session.py  # second visit
```

### How to debug CGI issues

**Issue: empty response from CGI**
```bash
# Test the script directly in terminal
REQUEST_METHOD=GET QUERY_STRING="name=test" python3 /var/www/cgi-bin/test.py
# Should print: Content-Type: text/html\r\n\r\n<html>...
```

**Issue: 500 error**
- Check `std::cerr` output — `_executeParent()` logs CGI stderr
- Add `print("STARTING", file=sys.stderr)` to script

**Issue: zombie processes**
```bash
# After running CGI requests:
ps aux | grep defunct
# Should be 0 — if not, waitpid() is missing or wrong
```

**Issue: timeout**
```bash
# Run a quick script
time curl http://localhost:8080/cgi-bin/slow.py
# Should return before _timeout (30) seconds
```

**Issue: cookies not working**
```bash
# Inspect headers
curl -v -c cookies.txt http://localhost:8080/
# Look for: Set-Cookie: session_id=xxxx; Max-Age=3600; Path=/; HttpOnly

curl -v -b cookies.txt http://localhost:8080/
# Look for: Cookie: session_id=xxxx in the request headers
```

**Issue: wrong interpreter**
```bash
# Check what getCgiPath returns for your extension
# Verify the binary exists and is executable
ls -la /usr/bin/python3
ls -la /usr/bin/php-cgi
which perl
```

### Debug checklist for new bugs

1. Does the request reach the server? → log in `Poller` when `accept()` fires
2. Is the request parsed correctly? → log `req.getMethod()` and `req.getScriptPath()`
3. Does the right Location match? → log in `_matchLocation()`
4. Is CGI detected? → log in `_isCGI()`
5. Does `execute()` return true? → log before and after
6. Is `_rawOutput` non-empty? → log `_rawOutput.size()`
7. Is `_parseOutput()` finding the separator? → log `headerEnd`
8. Is the Response built correctly? → log `resp.build()`

---

*Built with C++98 — no threads, no STL algorithms beyond basics, no C++11.*  
*Every feature is implemented from first principles.*
