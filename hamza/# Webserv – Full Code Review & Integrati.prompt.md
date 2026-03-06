# Webserv – Full Code Review & Integration Guide

## Table of Contents
1. [Your Role — What CGI and Logic Actually Do](#1-your-role)
2. [The Integration Problem — Exact Diagnosis](#2-integration-problem)
3. [What to Delete, Keep, or Change](#3-delete-keep-change)
4. [Step-by-Step Integration Plan](#4-step-by-step)
5. [Concepts Explained — Code You Copied from Teammates](#5-concepts-explained)

---

## 1. Your Role — What CGI and Logic Actually Do

Your folder (`hamza/`) is the **brain** of the server. The division of responsibilities is:

| Person | Input → Output | Summary |
|---|---|---|
| Meryem | config file → `Server`/`Location` objects | The **settings** of the server |
| Said | raw TCP bytes → `Request` object | The **incoming message**, parsed |
| **Hamza (you)** | `Request` + `Server` → `Response` | The **answer** — what to send back |

### The Router (`hamza/logic/Router.cpp`)

The Router is a traffic director. Every incoming request goes through `handleRequest()`, which does **exactly this**, in order:

1. Find the `Location` block (config block) that best matches the URL
2. If request method is not allowed → return `405 Method Not Allowed`
3. If body is too large → return `413 Request Entity Too Large`
4. If location has a redirect configured → return `301`/`302`
5. If URL has `.py`, `.php`, etc. in the extension map → run CGI
6. If `POST` and upload is enabled → save the uploaded file
7. Otherwise → serve a static file from disk

### The CGI Class (`hamza/logic/CGI.cpp`)

CGI means "run a script (Python, PHP, etc.) and use its output as the HTTP response."

What your CGI class does step by step:
1. **`buildEnvironment()`** — Fill a `map<string,string>` of variables like `REQUEST_METHOD=POST`, `QUERY_STRING=foo=bar`, `CONTENT_TYPE=text/plain`. This is how the script knows what the browser sent.
2. **`_setupPipes()`** — Create 3 pairs of pipe file descriptors:
   - `_inputPipe` — parent writes POST body → child reads it as stdin
   - `_outputPipe` — child writes its output → parent reads it as the response
   - `_errorPipe` — child writes errors → parent logs them
3. **`fork()`** — Create a child process
4. **`_executeChild()`** — In the child: redirect stdin/stdout/stderr to the pipes, then call `execve("/usr/bin/python3", ["python3", "script.py"], env)`. This replaces the child process with the Python interpreter.
5. **`_executeParent()`** — In the parent: use a `select()` loop to simultaneously write POST body to the script's stdin AND read the script's output from stdout, without freezing.
6. **Timeout** — If the script runs longer than 30 seconds, send `SIGTERM` then `SIGKILL` and return a `502` error.
7. **`_parseOutput()`** — CGI scripts output headers then a blank line then the body (e.g., `Content-Type: text/html\n\n<html>...`). This function splits them.

### Other Logic Files

| File | What It Does |
|---|---|
| `hamza/logic/StaticFile.cpp` | Read a file from disk and return it. Handles directories, index files, HEAD method (headers only, no body), DELETE, Last-Modified header, and directory traversal protection (`realpath()` prevents `../../etc/passwd` attacks) |
| `hamza/logic/AutoIndex.cpp` | When a directory has no index file and `autoindex on` is set, generate an HTML table listing of all files in that directory |
| `hamza/logic/Upload.cpp` | Write `req.getBody()` to a file in the configured upload directory. Extracts the filename from the `Content-Disposition` header if present |
| `hamza/logic/Session.cpp` | **Bonus feature.** In-memory cookie-based session store. Stores key-value pairs per session ID. Sessions expire after 1 hour. |

---

## 2. Integration Problem — Exact Diagnosis

The three sub-projects currently cannot be compiled together. The causes are:

### Cause 1: Two completely different `Server` classes

| Property | Hamza's `Server` (`hamza/include/Server.hpp`) | Meryem's `Server` (`meryem/Server.hpp`) |
|---|---|---|
| Get port | `int getPort() const` | `int& getport()` |
| Get root | `std::string getRoot() const` | `std::string& getroot()` |
| Get locations | `std::vector<Location> getLocations() const` | `std::vector<Location>& getlocation()` |
| Error pages | `map<int, string> _errorPages` | single `string errorPage` |
| CGI in Location | extension map `.py → /usr/bin/python3` | single `string cgiPass` |

### Cause 2: Two completely different `Location` classes

Meryem's `Location` has `cgiPass` (one interpreter for all CGI). Hamza's `Location` has a `map<string,string> _cgiExtensions` that maps each file extension to its interpreter. Hamza's approach is correct and matches how nginx works.

### Cause 3: Two HTTP parsers

Said built `HttpRequest` (a feed-based state machine class). Hamza built `parseRequest(Client&)` (a free function that operates on the `Client` state machine). They do exactly the same job. Only one can exist in the final project.

### Cause 4: Said's `HttpResponse` is coupled to Meryem's classes

`SAID/HttpResponse.hpp` line 11–12:
```cpp
#include "meryem/Server.hpp"
#include "meryem/Location.hpp"
```
It also stores `Server& _server` as a member. This makes it impossible to use Said's response class with Hamza's `Server`.

### Cause 5: Circular include

`meryem/Location.hpp` includes `"SAID/HttpRequest.hpp"` and `"SAID/HttpResponse.hpp"`.
`SAID/HttpResponse.hpp` includes `"meryem/Server.hpp"`.
`meryem/Server.hpp` includes `"meryem/Location.hpp"`.

**This is a circular include — it will not compile.**

### Cause 6: Said's CGI and Hamza's CGI both exist

Said wrote `HttpResponse::executeCgi()` inline in `HttpResponse.cpp`. Hamza wrote the full `CGI` class. They do the same thing. Said's version has a bug: it does not use `select()` to interleave stdin writes and stdout reads, which causes a **deadlock** when the POST body or CGI output exceeds the pipe buffer (~64KB on Linux).

---

## 3. What to Delete, Keep, or Change

### In `hamza/` — Keep everything, with minor notes

| File | Action | Reason |
|---|---|---|
| `hamza/logic/CGI.cpp` + `CGI.hpp` | **KEEP** | Best CGI implementation. Handles pipe deadlock, timeout, stderr logging. |
| `hamza/logic/Router.cpp` + `Router.hpp` | **KEEP** | Central dispatch. Clean logic. |
| `hamza/logic/StaticFile.cpp` | **KEEP** | Has directory traversal protection (`realpath()`). Said's version does not. |
| `hamza/logic/AutoIndex.cpp` | **KEEP** | Better HTML (sorted, sizes, timestamps). Said's version is a basic `<ul>`. |
| `hamza/logic/Upload.cpp` | **KEEP** | Correct. The `extern buildErrorResponse(int, string)` matches the 2-arg overload in `ErrorResponse.cpp`. |
| `hamza/logic/Session.cpp` + `Session.hpp` | **KEEP** | Bonus feature, correct implementation. |
| `hamza/core/Webserv.cpp` | **KEEP** | Full poll-loop, virtual-host dispatch, keep-alive, body size guard. This is the main server loop. |
| `hamza/core/Config.cpp` | **KEEP** | This becomes the config parser for the final project. |
| `hamza/core/Client.cpp`, `Server.cpp`, `Socket.cpp`, `Poller.cpp` | **KEEP** | Complete and correct. |
| `hamza/http/RequestParser.cpp` | **KEEP** | Full HTTP/1.1: chunked encoding, PATH_INFO splitting, URL decode. |
| `hamza/http/Response.cpp`, `ErrorResponse.cpp`, `Methods.cpp` | **KEEP** | Correct. |
| `hamza/http/Request.cpp` | **DELETE** | The file is empty. The `Request` class is fully defined in `Request.hpp`. |

### In `SAID/` — Delete and replace with Hamza's equivalents

| File | Action | Reason |
|---|---|---|
| `SAID/HttpRequest.hpp` + `HttpRequest.cpp` | **DELETE from final build** | Replaced by `hamza/http/RequestParser.cpp` which is already wired into the server loop. |
| `SAID/HttpResponse.hpp` + `HttpResponse.cpp` | **DELETE from final build** | Replaced by `hamza/http/Response.cpp` + `hamza/logic/Router.cpp`. All of Said's handlers (`handleGet`, `handlePost`, `handleDelete`, `executeCgi`) are already implemented separately. |
| Said's `_generateAutoindex()` | **Ignore** | Hamza's `AutoIndex.cpp` is better. |
| Said's `_loadErrorPage()` placeholder replacement | **Optional port** | The `{{STATUS_CODE}}` template substitution is a nice feature. You can add it to `hamza/http/ErrorResponse.cpp` if you want. |

### In `meryem/` — Fix the circular include, then decide

| File | Action | Reason |
|---|---|---|
| `meryem/Location.hpp` | **REMOVE lines** `#include "Server.hpp"`, `#include "SAID/HttpRequest.hpp"`, `#include "SAID/HttpResponse.hpp"` | These cause a circular dependency and don't belong in a data-structure header. |
| `meryem/ConfigFileParsing.cpp` | **Keep as reference** | Meryem's tokenizer approach is solid. But `hamza/core/Config.cpp` already works as the final config parser. |
| Meryem's `Location::cgiPass` | **Change to extension map** | `cgiPass` is a single path to one interpreter. Hamza's `map<string,string> _cgiExtensions` is the correct design. |

---

## 4. Step-by-Step Integration Plan

### Step 1 — Establish shared headers

Declare that **`hamza/include/`** holds the canonical shared classes:
- `Request.hpp` — parsed HTTP request
- `Response.hpp` — HTTP response to build
- `Server.hpp` — server configuration
- `Location.hpp` — location block configuration
- `Client.hpp` — per-connection state

Every `.cpp` file in the final project includes these. Said and Meryem stop using their own versions.

### Step 2 — Break the circular include

In `meryem/Location.hpp`, remove:
```cpp
// DELETE these three lines:
#include "Server.hpp"
#include "SAID/HttpRequest.hpp"
#include "SAID/HttpResponse.hpp"
```

### Step 3 — Remove Said's HTTP parser from the final build

`Said/HttpRequest` is not called from anywhere in Hamza's server. The final `main()` in `hamza/core/Webserv.cpp` uses `parseRequest(Client&)` from `hamza/http/RequestParser.cpp`. Simply do not compile `SAID/HttpRequest.cpp` in the final `Makefile`.

### Step 4 — Remove Said's HttpResponse from the final build

`Router::handleRequest()` already does everything `HttpResponse::buildResponse()` does, and does it better. Do not compile `SAID/HttpResponse.cpp` in the final `Makefile`.

### Step 5 — Remove the duplicate CGI

Said's `HttpResponse::executeCgi()` / `_handleCgi()` is replaced by Hamza's `CGI` class. It's deleted along with `HttpResponse.cpp` in Step 4.

### Step 6 — Adapt Meryem's config output to Hamza's Server class

There are two options:

**Option A (Easiest):** Use `hamza/core/Config.cpp` as the config file parser. It already produces `vector<Server>` using Hamza's classes. Tell Meryem her parser is used as a reference for the config syntax, but the code that runs is Hamza's.

**Option B:** Adapt Meryem's `ConfigFileParsing.cpp` to call Hamza's `Server`/`Location` setters instead of Meryem's. Example:
```cpp
// Meryem's current code:
server.getport() = 8080;         // her Server

// Change to Hamza's setter:
server.setPort(8080);            // Hamza's Server
```

### Step 7 — Fix the CGI extension config

Meryem's config currently stores `cgi_pass /usr/bin/python3` (one interpreter).
Hamza's Router does `loc.getCgiInterpreter(ext)` — it needs a per-extension map.

Tell Meryem to change her `Location` to use:
```cpp
std::map<std::string, std::string> cgiExtensions; // ".py" -> "/usr/bin/python3"
```

Or simply use Hamza's `Location` class which already has this.

The config file format changes from:
```nginx
cgi_pass /usr/bin/python3;
```
to:
```nginx
cgi .py /usr/bin/python3;
cgi .php /usr/bin/php-cgi;
```

### Step 8 — Wire Session into the server (bonus)

In `hamza/core/Webserv.cpp`, add a `Session _session` private member to `Webserv`, then inside `_readClient()` after `router.handleRequest()`:
```cpp
std::string sessId = _session.startSession(c.request);
resp.addHeader("Set-Cookie", "SESSID=" + sessId + "; Path=/");
```

### Step 9 — Final Makefile sources

The final `Makefile` in `hamza/` should compile exactly these files:
```
core/Client.cpp
core/Config.cpp
core/Location.cpp
core/Poller.cpp
core/Server.cpp
core/Socket.cpp
core/Webserv.cpp
http/ErrorResponse.cpp
http/Methods.cpp
http/RequestParser.cpp
http/Response.cpp
logic/AutoIndex.cpp
logic/CGI.cpp
logic/Router.cpp
logic/Session.cpp
logic/StaticFile.cpp
logic/Upload.cpp
```
Do **not** include anything from `SAID/` or `meryem/` in the compile line.

### Verification

```bash
cd hamza && make

# Static file
curl http://localhost:8080/

# 404
curl http://localhost:8080/nonexistent

# CGI GET
curl http://localhost:8080/cgi-bin/hello.py

# CGI POST
curl -X POST -d "name=hamza" http://localhost:8080/cgi-bin/form.py

# File upload
curl -X POST --data-binary @myfile.txt http://localhost:8080/uploads/myfile.txt

# Autoindex (directory with no index.html)
curl http://localhost:8080/files/

# DELETE
curl -X DELETE http://localhost:8080/uploads/myfile.txt

# Method not allowed
curl -X POST http://localhost:8080/   # expect 405
```

---

## 5. Concepts Explained — Code You Copied or Borrowed from Teammates

### Concept A — Getter conventions: `getPort()` vs `getport()`

Meryem's `Server` returns non-const references:
```cpp
int& Server::getport() { return port; }
// caller can write: srv.getport() = 8080;
```

Hamza's `Server` uses const getters + separate setters:
```cpp
int getPort() const { return _port; }
void setPort(int p) { _port = p; }
```

**Which is correct?**
Meryem's approach allows any code to mutate the server's port at any time by accident (e.g., `srv.getport() -= 1;`). Hamza's approach requires you to call `setPort()` intentionally. The const-getter + setter pattern is standard OOP encapsulation and is what you should use.

---

### Concept B — `cgiPass` (single string) vs extension map

Said's `HttpResponse::_isCgiFile()`:
```cpp
bool HttpResponse::_isCgiFile(const std::string& path) {
    std::string ext = path.substr(path.find_last_of("."));
    return (ext == ".py" || ext == ".sh" || ext == ".php" || ext == ".cgi");
}
```
This hardcodes which extensions are CGI scripts. You cannot configure it from the config file.

Meryem's config stores a single `cgi_pass /usr/bin/python3` — one interpreter for everything.

Hamza's `Location` has:
```cpp
std::map<std::string, std::string> _cgiExtensions;
// ".py" -> "/usr/bin/python3"
// ".php" -> "/usr/bin/php-cgi"
```
populated from the config:
```nginx
cgi .py /usr/bin/python3;
cgi .php /usr/bin/php-cgi;
```

**Why the map is correct:** Different script types need different interpreters. The map lets you configure any combination without recompiling the server.

---

### Concept C — Feed-based HTTP parsing (`HttpRequest::feed()`) vs state machine in Client

Said's parser:
```cpp
class HttpRequest {
    enum State { REQUEST_LINE, HEADERS, BODY, DONE, ERROR } _state;
    bool feed(const std::string& data);
};
```

Hamza's parser is a free function that mutates the `Client` struct directly:
```cpp
void parseRequest(Client& c);  // c holds readBuf, state, request
```

**Why you need an incremental parser at all:**
TCP does not deliver data in complete HTTP messages. A single `recv()` call might return only the first half of the request headers. Both approaches implement the same state machine idea. Hamza's is already wired into `Webserv::_readClient()`.

---

### Concept D — Three pipes and the `select()` interleave in CGI

**Why three pipes?**
- `_inputPipe`: parent writes POST body → child reads as `stdin`
- `_outputPipe`: child writes response → parent reads as HTTP response body
- `_errorPipe`: child writes error messages → parent logs them

**Why `select()` instead of write-then-read?**

The naive approach:
```cpp
write(_inputPipe[1], body.c_str(), body.size()); // write POST body first
read(_outputPipe[0], buf, ...);                   // then read output
```

**This deadlocks** when either side produces more data than the pipe buffer (~65KB on Linux):
- Parent blocks on `write()` because the child hasn't drained its stdin yet.
- Child blocks on `write()` to stdout because the parent hasn't started reading yet.
- Neither process moves. Server hangs.

The `select()` loop in `_executeParent()` interleaves both operations:
```
while (data to write OR data to read):
    select() — wait for any ready fd
    if stdin writable:  write a chunk of POST body
    if stdout readable: read a chunk of CGI output
    if stderr readable: read a chunk of error output
    if timeout exceeded: kill child, return 502
```

---

### Concept E — `extern` function declarations without a header

In `hamza/logic/Router.cpp`:
```cpp
extern Response serveStaticFile(const Request& req, const Server& srv, const Location& loc);
extern Response handleUpload(const Request& req, const Location& loc);
extern Response buildErrorResponse(int code, const std::string& text, const Server& srv);
```

These lines tell the compiler: "this function is defined in another `.cpp` file; the linker will resolve it."

**The risk:** If you change the function signature in `StaticFile.cpp` but forget to update the `extern` in `Router.cpp`, the compiler won't catch it — you'll get a linker error or silent undefined behavior.

**Best practice:** Create `hamza/include/Handlers.hpp` with these declarations. Both the implementation file and `Router.cpp` include it. The compiler then catches any mismatch.

---

### Concept F — Why `_exit(1)` in the CGI child, not `exit(1)`

In `_executeChild()`:
```cpp
if (dup2(_inputPipe[0], STDIN_FILENO) == -1)   _exit(1);
```

`exit()` runs C++ destructors and `atexit()` handlers from the parent's runtime. In a forked child, this can flush the parent's stdio buffers a second time, corrupting output, or close file descriptors the parent is still using.

`_exit()` terminates the process immediately at the kernel level — no C++ cleanup. This is always the correct choice in a `fork()`+`execve()` pattern.

---

### Concept G — Closing inherited file descriptors in the child

```cpp
for (int fd = 3; fd < 1024; fd++)
    close(fd);
```

When `fork()` creates the child, it inherits every open fd from the parent: all listening sockets, all client sockets, log files, etc.

If not closed:
- The listening sockets stay open in the child. When the parent closes a socket, the OS keeps it alive because the child still holds a reference. New connections can appear to hang.
- After `execve()`, the child's memory is replaced but inherited fds remain open. The CGI script could read or write to sockets it shouldn't touch.

Closing all fds above 2 right before `execve()` is the correct, secure pattern for CGI.
