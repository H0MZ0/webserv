# CGI Deep Dive — 42 Webserv

> A teacher-style explanation of your own CGI code. Read slowly and enjoy the "aha" moments.

---

## 1. Big Picture — What Does the CGI Module Do?

Imagine your web server is a waiter in a restaurant.

- Most of the time, the waiter just **fetches items off a shelf** (static files: HTML, CSS, images).
- But sometimes a customer orders something **freshly cooked** — the waiter must go to the **kitchen**, hand the chef the order, wait for the food to be cooked, and then bring it back.

**CGI (Common Gateway Interface) is the kitchen.**

When a client requests a `.py`, `.php`, or `.sh` file, your server cannot just "send" that file — it needs to **run** it and send back the *output*. The CGI system is the plumbing that makes that happen: it launches the script as a real Linux process, feeds it the request data, and captures what the script prints to stdout.

### When does the server use CGI?

In [HttpResponse.cpp](file:///home/h0mz0/Desktop/webserv/src/http/HttpResponse.cpp), two places trigger CGI detection:

```cpp
// In handleGet() and handlePost():
if (_location != NULL && !_location->getcgipass().empty()) {
    if (_isCgiFile(fullPath)) {
        // _handleCgi(); ← CGI would be invoked here
    }
}
```

And [_isCgiFile()](file:///home/h0mz0/Desktop/webserv/src/http/HttpResponse.cpp#244-253) checks the file extension:

```cpp
return (ext == ".py" || ext == ".sh" || ext == ".php" || ext == ".cgi");
```

So the formula is: **location block has `cgi_pass` configured** AND **the file has a CGI extension** → use CGI.

> [!NOTE]
> You'll notice `_handleCgi()` calls are currently commented out. The CGI class is fully implemented and ready — it just needs to be wired into the response handler.

---

## 2. Execution Flow — Step by Step

Here's the complete journey from HTTP request to CGI response:

```
1. Client sends:  GET /cgi-bin/hello.py HTTP/1.1

2. Server reads the raw bytes into HttpRequest (_state machine: REQUEST_LINE → HEADERS → BODY → DONE)

3. HttpResponse is constructed. _matchLocation() finds the best matching Location block.

4. buildResponse() is called:
   - Method is allowed? ✓
   - handleGet() is called
   - _buildFullPath() gives us e.g. "./www/cgi-bin/hello.py"
   - _isCgiFile("hello.py") returns true
   - _handleCgi() should be called (currently commented out)

5. CGI object is created and configured:
   cgi.setScriptPath("./www/cgi-bin/hello.py");
   cgi.setInterpreter("/usr/bin/python3");
   cgi.setRequestBody(body);         // for POST
   cgi.buildEnvironment(req, srv, loc);  // sets up env vars

6. cgi.startCGI() is called:
   - _setupPipes() creates two pipes (input + output)
   - fork() splits the process into parent + child
   - Child calls _executeChild():
       • dup2() rewires stdin/stdout to the pipes
       • execve() replaces the child with python3 hello.py
   - Parent keeps write-end of input pipe, read-end of output pipe

7. Event loop (non-blocking):
   - Parent writes POST body → input pipe → child's stdin
   - Child script reads stdin, does its work, prints to stdout
   - Parent reads child's stdout via output pipe into _rawOutput

8. cgi.isDone() polls with waitpid(WNOHANG) until child exits

9. cgi.parseOutput() splits the raw output into:
   - CGI headers (e.g. "Content-Type: text/html")
   - Response body (the actual HTML)

10. Server wraps it in an HTTP response and sends it to the client.
```

---

## 3. File-by-File Explanation

### [src/cgi/CGI.hpp](file:///home/h0mz0/Desktop/webserv/src/cgi/CGI.hpp) — The Blueprint

This is the **header file / interface** of the CGI class. Think of it as a menu that lists everything the CGI object can do, without showing the actual recipes.

| Member | Type | Purpose |
|---|---|---|
| `_envVars` | `map<string,string>` | Stores all CGI environment variables |
| `_scriptPath` | `string` | Path to the script file (e.g. `./www/hello.py`) |
| `_interpreterPath` | `string` | Path to the interpreter (e.g. [/usr/bin/python3](file:///usr/bin/python3)) |
| `_body` | `string` | The HTTP request body (for POST requests) |
| `_inputPipe[2]` | `int[2]` | Pipe to write data *to* the child's stdin |
| `_outputPipe[2]` | `int[2]` | Pipe to read data *from* the child's stdout |
| `_pid` | `pid_t` | PID of the child process created by `fork()` |
| `_timeout` | `int` | Max seconds before killing the child (default: 30) |
| `_rawOutput` | `string` | Everything the script ever printed |
| `_cgiHeaders` | `map<string,string>` | Headers parsed out of `_rawOutput` |
| `_responseBody` | `string` | Body parsed out of `_rawOutput` |
| `_startTime` | `time_t` | When the child was forked (for timeout) |

The copy constructor and `operator=` are declared **private** — this is the "Rule of Three" pattern that prevents accidental copying of an object that holds live file descriptors and a PID.

---

### [src/cgi/CGI.cpp](file:///home/h0mz0/Desktop/webserv/src/cgi/CGI.cpp) — The Engine Room

This is the most important file. Let's walk through each logical group of functions.

#### 🔧 Static helper functions (top of file)

```cpp
static std::string _getHeaderValue(const HttpRequest& req, const std::string& key)
```
Simple lookup in the request's header map. Returns empty string if not found.

```cpp
static std::string _toHttpEnvKey(const std::string& headerName)
```
CGI env variables follow a convention: HTTP headers are uppercased and prefixed with `HTTP_`. Dashes become underscores.
- `"content-type"` → `"HTTP_CONTENT_TYPE"`
- `"accept-encoding"` → `"HTTP_ACCEPT_ENCODING"`

#### 🌱 Constructor & Destructor

```cpp
CGI::CGI() : _pid(-1), _exitStatus(-1), _timeout(30), _startTime(0) {
    _inputPipe[0] = _inputPipe[1] = -1;
    _outputPipe[0] = _outputPipe[1] = -1;
}
```
Every pipe FD starts as `-1` (the "not open" sentinel). The destructor calls [_closePipes()](file:///home/h0mz0/Desktop/webserv/src/cgi/CGI.cpp#117-123) and [killCGI()](file:///home/h0mz0/Desktop/webserv/src/cgi/CGI.cpp#232-239) — so if the object is destroyed while a script is still running, the child gets killed and pipes are cleaned up. **This is defensive programming.**

#### 🌍 [buildEnvironment()](file:///home/h0mz0/Desktop/webserv/src/cgi/CGI.cpp#52-104) — Setting Up the CGI World

This function is the most "CGI spec" part. CGI scripts don't receive the HTTP request as a C++ object — they receive it through **environment variables**.

```cpp
_envVars["GATEWAY_INTERFACE"] = "CGI/1.1";     // protocol version
_envVars["REQUEST_METHOD"]    = req.getMethod(); // GET or POST
_envVars["QUERY_STRING"]      = query;           // ?foo=bar
_envVars["CONTENT_TYPE"]      = contentType;     // for POST
_envVars["CONTENT_LENGTH"]    = contentLength;   // for POST
_envVars["SCRIPT_FILENAME"]   = _scriptPath;     // script path
_envVars["DOCUMENT_ROOT"]     = docRoot;
```

Then it loops through **every HTTP header** and adds them as `HTTP_*` variables:

```cpp
for (...all headers...) 
    _envVars[_toHttpEnvKey(it->first)] = it->second;
```

So if the browser sent `Cookie: SESSID=abc`, the script will see `HTTP_COOKIE=SESSID=abc` in its environment.

#### 🔩 [_setupPipes()](file:///home/h0mz0/Desktop/webserv/src/cgi/CGI.cpp#109-116) — Creating the Communication Channels

```cpp
pipe(_inputPipe);   // [0]=read end, [1]=write end
pipe(_outputPipe);  // [0]=read end, [1]=write end
fcntl(_outputPipe[0], F_SETFL, O_NONBLOCK);  // parent's read is non-blocking
fcntl(_inputPipe[1],  F_SETFL, O_NONBLOCK);  // parent's write is non-blocking
```

A `pipe()` creates two connected file descriptors: whatever you write into `[1]` comes out of `[0]`. Two pipes = two-way communication.

The `O_NONBLOCK` flag is critical for the event loop: when reading from the output pipe, if the child hasn't written anything yet, the [read()](file:///home/h0mz0/Desktop/webserv/src/http/HttpResponse.cpp#162-218) call returns immediately (instead of freezing forever).

#### 🔀 [startCGI()](file:///home/h0mz0/Desktop/webserv/src/cgi/CGI.cpp#158-175) — The Big Bang

```cpp
bool CGI::startCGI() {
    _setupPipes();
    _startTime = time(NULL);
    _pid = fork();           // ← THE SPLIT
    if (_pid == -1) return false;
    if (_pid == 0) _executeChild();  // ← child takes this branch
    
    // Only parent reaches here
    close(_inputPipe[0]);   // parent will never read from its own input pipe
    close(_outputPipe[1]);  // parent will never write to its own output pipe
    return true;
}
```

After `fork()`, **two processes run the same code simultaneously**. The only difference is the return value of `fork()`:
- In the **child**: `fork()` returned `0` → calls [_executeChild()](file:///home/h0mz0/Desktop/webserv/src/cgi/CGI.cpp#144-157)
- In the **parent**: `fork()` returned the child's PID → continues past the [if](file:///home/h0mz0/Desktop/webserv/src/cgi/Session.hpp#25-27)

The parent then closes the pipe ends it doesn't use. This is important: if the parent kept the write end of the output pipe open, the child's EOF signal would never arrive.

#### 👶 [_executeChild()](file:///home/h0mz0/Desktop/webserv/src/cgi/CGI.cpp#144-157) — Becoming the Script

```cpp
void CGI::_executeChild() {
    dup2(_inputPipe[0], STDIN_FILENO);   // stdin  ← read end of input pipe
    dup2(_outputPipe[1], STDOUT_FILENO); // stdout → write end of output pipe
    _closePipes();
    
    for (int fd = 3; fd < 1024; fd++) close(fd);  // close all inherited FDs
    
    char** env = _envToArray();
    char* const args[] = {interpreter, scriptPath, NULL};
    execve(_interpreterPath.c_str(), args, env);
    _exit(1);  // only reached if execve fails
}
```

`dup2(old_fd, new_fd)` duplicates a file descriptor. After `dup2(_inputPipe[0], STDIN_FILENO)`:
- Anything written to the input pipe by the parent → appears on the child's `stdin`

After `dup2(_outputPipe[1], STDOUT_FILENO)`:
- Anything the script `print()`s → goes into the output pipe → parent reads it

Then `execve()` **replaces** the child process entirely with `python3 hello.py`. The child's memory is wiped, the Python interpreter loads, and `hello.py` starts running with those environment variables set.

#### 📤 [writeBodyChunk()](file:///home/h0mz0/Desktop/webserv/src/cgi/CGI.cpp#180-199) and [readOutputChunk()](file:///home/h0mz0/Desktop/webserv/src/cgi/CGI.cpp#200-211) — Event Loop Integration

These are called by the event loop when the file descriptors are ready:

```cpp
ssize_t CGI::writeBodyChunk() {
    ssize_t bytes = write(_inputPipe[1], _body.c_str(), _body.size());
    if (bytes > 0) _body.erase(0, bytes);  // remove what was written
    // ...handles EAGAIN (pipe full, try again later)
    if (_body.empty()) { close(_inputPipe[1]); ... } // signal EOF to child
}
```

```cpp
ssize_t CGI::readOutputChunk() {
    char buffer[4096];
    ssize_t bytes = read(_outputPipe[0], buffer, sizeof(buffer));
    if (bytes > 0) _rawOutput.append(buffer, bytes);
    if (bytes == 0) { close(_outputPipe[0]); ... } // child closed its stdout
}
```

#### ⏱️ [isDone()](file:///home/h0mz0/Desktop/webserv/src/cgi/CGI.cpp#212-223), [checkTimeout()](file:///home/h0mz0/Desktop/webserv/src/cgi/CGI.cpp#224-231), [killCGI()](file:///home/h0mz0/Desktop/webserv/src/cgi/CGI.cpp#232-239)

```cpp
bool CGI::isDone() {
    pid_t res = waitpid(_pid, &status, WNOHANG);  // non-blocking check
    if (res == _pid) { /* child finished */ return true; }
    return false;
}
```
`WNOHANG` means: "check if child is done, but don't wait — come back later."

```cpp
bool CGI::checkTimeout() {
    if (_pid > 0 && (time(NULL) - _startTime) >= _timeout) {
        killCGI();
        return true;
    }
    return false;
}
void CGI::killCGI() {
    kill(_pid, SIGKILL);      // force-terminate the child
    waitpid(_pid, NULL, 0);   // reap the zombie
    _pid = -1;
}
```

If a script runs longer than 30 seconds (default), it gets `SIGKILL`ed. `waitpid()` after [kill()](file:///home/h0mz0/Desktop/webserv/src/cgi/CGI.cpp#232-239) is essential — without it you'd have a zombie process.

#### 🔬 [parseOutput()](file:///home/h0mz0/Desktop/webserv/src/cgi/CGI.cpp#240-261) — Making Sense of the Script's Response

A CGI script's complete output looks like this:
```
Content-Type: text/html\r\n
\r\n
<html><body>Hello!</body></html>
```

[parseOutput()](file:///home/h0mz0/Desktop/webserv/src/cgi/CGI.cpp#240-261) finds the blank line separating headers from body, splits there, and parses the headers into `_cgiHeaders`:

```cpp
size_t sep = _rawOutput.find("\r\n\r\n");  // try Windows line endings first
size_t skip = 4;
if (sep == std::string::npos) { sep = _rawOutput.find("\n\n"); skip = 2; } // try Unix
// everything before sep = headers, everything after = body
```

---

### [src/cgi/Session.hpp](file:///home/h0mz0/Desktop/webserv/src/cgi/Session.hpp) — The Lobby's Guest Book

The [Session](file:///home/h0mz0/Desktop/webserv/src/cgi/Session.hpp#9-28) class is a **bonus feature** — it implements persistent state between requests (like "you are logged in"). It lives entirely in server memory (no database).

| Member | Purpose |
|---|---|
| `_sessions` | `map<sessionId → map<key → value>>` — the actual data |
| `_expiry` | `map<sessionId → time_t>` — when the session expires |
| `_lifetime` | How many seconds a session lives (default 1 hour) |

---

### [src/cgi/Session.cpp](file:///home/h0mz0/Desktop/webserv/src/cgi/Session.cpp) — The Receptionist

#### [generateId()](file:///home/h0mz0/Desktop/webserv/src/cgi/Session.cpp#9-24) — Creating a Session ID

```cpp
static std::string generateId() {
    static bool seeded = false;
    if (!seeded) { std::srand((unsigned)std::time(NULL)); seeded = true; }
    // generates 8 × 8 hex chars = 64-char random ID
}
```
Uses `rand()` seeded by the current timestamp. Not cryptographically secure, but sufficient for 42's purposes.

#### [startSession()](file:///home/h0mz0/Desktop/webserv/src/cgi/Session.cpp#27-44) — The Velvet Rope

```cpp
std::string Session::startSession(const HttpRequest& req) {
    std::string id = extractSessionId(req);    // check if client has a cookie
    if (!id.empty() && exists(id)) return id; // re-use existing session
    
    id = generateId();          // new visitor → new ID
    _sessions[id];              // create empty data map
    _expiry[id] = time(NULL) + _lifetime;
    return id;
}
```

#### [extractSessionId()](file:///home/h0mz0/Desktop/webserv/src/cgi/Session.cpp#45-62) — Reading the Cookie

```cpp
std::string cookieHeader = headerIt->second;  // e.g. "SESSID=abc123; lang=en"
size_t pos = cookieHeader.find("SESSID=");
pos += 7;  // skip past "SESSID="
size_t end = cookieHeader.find(';', pos);     // find end of this cookie value
return cookieHeader.substr(pos, end - pos);   // return "abc123"
```

#### [buildSetCookieHeader()](file:///home/h0mz0/Desktop/webserv/src/cgi/Session.cpp#63-68) — Giving the Client Their Key

```cpp
return "SESSID=" + id + "; Path=/; HttpOnly; Max-Age=" + lifetime;
```

This string goes into the HTTP response header `Set-Cookie`. The browser stores it and sends it back on every future request.

#### [exists()](file:///home/h0mz0/Desktop/webserv/src/cgi/Session.cpp#87-92) — Is This Session Still Valid?

```cpp
bool Session::exists(const std::string& id) const {
    ...
    return std::time(NULL) < it->second;  // now < expiry means still valid
}
```

#### [cleanup()](file:///home/h0mz0/Desktop/webserv/src/cgi/Session.cpp#93-105) — Garbage Collection

```cpp
void Session::cleanup() {
    time_t now = time(NULL);
    // iterate and erase all sessions where now >= expiry
}
```
This should be called periodically to prevent unbounded memory growth.

---

## 4. Important System Concepts

### `fork()` — The Cell Division of Processes

When your program calls `fork()`, the OS creates an **exact clone** of the current process: same memory, same open files, same code. But from that moment, they are independent.

```
[webserv] calls fork()
    ├── [webserv parent] — gets child's PID, continues serving requests
    └── [child copy]     — gets 0, will be replaced by execve()
```

Think of it like photocopying a document — both copies start identical, but you can then write different things on each.

### `execve()` — The Metamorphosis

`execve(path, args, env)` **completely replaces** the calling process with a new program. The child process running webserv code is erased, and Python (or bash) is loaded in its place.

```
Child process (webserv C++ code)
    ↓ execve("/usr/bin/python3", ["python3", "hello.py", NULL], env)
Child process (Python interpreter running hello.py)
```

The key insight: the **pipe file descriptors survive** across `execve()` because `dup2()` already pointed them to stdin/stdout, which Python uses naturally.

### `pipe()` — The Invisible Tube

```
pipe(fd[2]);
// fd[0] = read end  (you pull data out here)
// fd[1] = write end (you push data in here)
```

Whatever bytes you write into `fd[1]` come out of `fd[0]`. The kernel buffers them in between. Crucially: if you write into `fd[1]` and then [read()](file:///home/h0mz0/Desktop/webserv/src/http/HttpResponse.cpp#162-218) from `fd[0]` in **the same process**, it works — but your code uses two pipes so two *different* processes can communicate.

```
Parent writes to  _inputPipe[1]
Child reads from  _inputPipe[0]  (because dup2 pointed it to stdin)

Child writes to   _outputPipe[1] (because dup2 pointed it to stdout)  
Parent reads from _outputPipe[0]
```

### Environment Variables — The Script's Context

Before running a CGI script, your server packs all the request information into key-value pairs and passes them through `execve()`'s third argument. The script accesses them with `os.environ` (Python) or `getenv()` (C).

```python
# hello.py can just do:
import os
method = os.environ["REQUEST_METHOD"]   # "GET" or "POST"
query  = os.environ["QUERY_STRING"]     # "name=Alice&age=30"
body   = sys.stdin.read(int(os.environ["CONTENT_LENGTH"]))  # POST body
```

### How CGI Scripts Communicate

| Direction | Mechanism |
|---|---|
| Server → Script (request metadata) | Environment variables |
| Server → Script (POST body) | stdin (via input pipe) |
| Script → Server (response) | stdout (via output pipe) |
| Script → Server (errors) | stderr |

The script **must** print its headers first, then a blank line, then the body:

```python
print("Content-Type: text/html")
print("")  # ← the blank line that separates headers from body
print("<html><body>Hello World!</body></html>")
```

---

## 5. Code Walkthrough — The Most Important Functions

### Walking Through [buildEnvironment()](file:///home/h0mz0/Desktop/webserv/src/cgi/CGI.cpp#52-104)

```cpp
// Step 1: Parse the URI to separate path from query string
std::string uri = req.getUri();  // e.g. "/cgi-bin/hello.py?name=Alice"
size_t qPos = uri.find('?');
// path  = "/cgi-bin/hello.py"
// query = "name=Alice"

// Step 2: Set mandatory CGI variables
_envVars["REQUEST_METHOD"] = req.getMethod();  // "GET"
_envVars["QUERY_STRING"]   = query;            // "name=Alice"
_envVars["PATH_INFO"]      = path;             // "/cgi-bin/hello.py"

// Step 3: Build SCRIPT_FILENAME
// Uses _scriptPath if set, otherwise constructs from docRoot + path
_envVars["SCRIPT_FILENAME"] = _scriptPath.empty() ? (docRoot + path) : _scriptPath;

// Step 4: Handle CONTENT_LENGTH for POST
// If the header didn't provide it, compute it from the stored body
std::ostringstream lenStream;
lenStream << _body.size();
contentLength = lenStream.str();

// Step 5: Promote all HTTP headers to HTTP_* env vars
for (...all headers...)
    _envVars[_toHttpEnvKey(header_name)] = header_value;
```

### Walking Through [startCGI()](file:///home/h0mz0/Desktop/webserv/src/cgi/CGI.cpp#158-175)

```cpp
_setupPipes();           // Create 2 pipes: input[2] and output[2]
_startTime = time(NULL); // Start the timeout clock

_pid = fork();           // ← OS creates child process here

if (_pid == 0) {         // This is the CHILD
    _executeChild();     // → dup2, execve
    // never returns
}

// This is the PARENT (only parent reaches here)
close(_inputPipe[0]);   // Parent won't read its own input pipe
close(_outputPipe[1]);  // Parent won't write to output pipe
return true;
```

### Walking Through [_executeChild()](file:///home/h0mz0/Desktop/webserv/src/cgi/CGI.cpp#144-157)

```cpp
// Rewire stdin: instead of keyboard, read from the pipe
dup2(_inputPipe[0], STDIN_FILENO);  
// Rewire stdout: instead of terminal, write to the pipe
dup2(_outputPipe[1], STDOUT_FILENO);

// Close ALL pipe FDs (now that they're duplicated to stdin/stdout)
_closePipes();

// Close any other inherited file descriptors (sockets, etc.)
for (int fd = 3; fd < 1024; fd++) close(fd);

// Build the environment array: ["KEY=VALUE", "KEY=VALUE", ..., NULL]
char** env = _envToArray();

// Build the argv: ["/usr/bin/python3", "./www/hello.py", NULL]
char* const args[] = {interpreter, scriptPath, NULL};

// REPLACE this child process with python3
execve(_interpreterPath.c_str(), args, env);

// If we get here, execve failed
_exit(1);
```

### Walking Through [parseOutput()](file:///home/h0mz0/Desktop/webserv/src/cgi/CGI.cpp#240-261)

```cpp
// The raw output might be:
// "Content-Type: text/html\r\n\r\n<html>Hello</html>"

// Find the blank line
size_t sep = _rawOutput.find("\r\n\r\n");
if (sep == npos) sep = _rawOutput.find("\n\n");  // also accept Unix line endings

// Split into header block and body
std::string headerBlock = _rawOutput.substr(0, sep);   // "Content-Type: text/html"
_responseBody = _rawOutput.substr(sep + skip);          // "<html>Hello</html>"

// Parse each header line into the map
// "Content-Type: text/html" → _cgiHeaders["Content-Type"] = "text/html"
std::istringstream stream(headerBlock);
std::string line;
while (std::getline(stream, line)) {
    size_t colon = line.find(": ");
    _cgiHeaders[line.substr(0, colon)] = line.substr(colon + 2);
}
```

---

## 6. Visual Flow

```
CLIENT
  │
  │  GET /cgi-bin/hello.py?name=Alice HTTP/1.1
  │  Host: localhost
  ▼
WEBSERV (main event loop)
  │
  ├─ HttpRequest::feed() → parses raw bytes → state machine DONE
  │
  ├─ HttpResponse constructed → _matchLocation() → finds "/cgi-bin" block
  │
  ├─ buildResponse() → handleGet() → _isCgiFile() == true
  │
  ├─ CGI cgi;
  │   cgi.setScriptPath("./www/cgi-bin/hello.py")
  │   cgi.setInterpreter("/usr/bin/python3")
  │   cgi.buildEnvironment(req, srv, loc)
  │     ↳ _envVars["REQUEST_METHOD"] = "GET"
  │     ↳ _envVars["QUERY_STRING"]   = "name=Alice"
  │     ↳ ... (20+ variables)
  │
  ├─ cgi.startCGI()
  │   ├─ pipe(_inputPipe)   → [read|write]
  │   ├─ pipe(_outputPipe)  → [read|write]
  │   └─ fork()
  │       │
  │       ├── PARENT: closes unused pipe ends
  │       │           registers FDs with event loop (epoll/poll)
  │       │
  │       └── CHILD:  dup2(inputPipe[0]  → stdin)
  │                   dup2(outputPipe[1] → stdout)
  │                   close all other FDs
  │                   execve("/usr/bin/python3", ["python3", "hello.py"], env)
  │                        ↓
  │                   [Python process starts]
  │                   import os, sys
  │                   name = os.environ["QUERY_STRING"]  # "name=Alice"
  │                   print("Content-Type: text/html")
  │                   print("")
  │                   print("Hello, " + name + "!")
  │                   [Python exits → EOF on outputPipe]
  │
  ├─ Event loop detects outputPipe[0] is readable
  │   cgi.readOutputChunk() → _rawOutput = "Content-Type: text/html\n\nHello, name=Alice!"
  │
  ├─ cgi.isDone() → waitpid(WNOHANG) → child exited → true
  │
  ├─ cgi.parseOutput()
  │   ↳ _cgiHeaders["Content-Type"] = "text/html"
  │   ↳ _responseBody = "Hello, name=Alice!"
  │
  └─ Server builds HTTP response:
       HTTP/1.1 200 OK\r\n
       Content-Type: text/html\r\n
       Content-Length: 18\r\n
       \r\n
       Hello, name=Alice!
  │
  ▼
CLIENT receives response
```

---

## 7. Understanding Check — 5 Questions

These questions test real understanding, not memorization. Think carefully before answering.

**Q1.** After `fork()` is called in [startCGI()](file:///home/h0mz0/Desktop/webserv/src/cgi/CGI.cpp#158-175), why does the **parent** immediately close `_inputPipe[0]` and `_outputPipe[1]`? What specific bug would happen if you forgot to close `_outputPipe[1]`?

---

**Q2.** In [_executeChild()](file:///home/h0mz0/Desktop/webserv/src/cgi/CGI.cpp#144-157), there is a loop:
```cpp
for (int fd = 3; fd < 1024; fd++) close(fd);
```
Why is this necessary? What problem could arise if you skipped this and the Python script ran for a long time?

---

**Q3.** The [writeBodyChunk()](file:///home/h0mz0/Desktop/webserv/src/cgi/CGI.cpp#180-199) function handles `EAGAIN` like this:
```cpp
else if (bytes == -1 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR))
    return 0;
```
Why is this *not* an error? What does `EAGAIN` mean in this context, and how does the event loop deal with it?

---

**Q4.** Look at `Session::exists()`:
```cpp
return std::time(NULL) < it->second;
```
If you add a session at 14:00 with a 3600-second lifetime, at exactly what point does [exists()](file:///home/h0mz0/Desktop/webserv/src/cgi/Session.cpp#87-92) return `false`? What would happen if a user makes a request at 14:59:59 and then another at 15:00:01?

---

**Q5.** In [buildEnvironment()](file:///home/h0mz0/Desktop/webserv/src/cgi/CGI.cpp#52-104), the `REDIRECT_STATUS` variable is set to `"200"`:
```cpp
_envVars["REDIRECT_STATUS"] = "200";
```
Why does PHP specifically require this variable? What would malfunction if you removed it, and why?

---

*Good luck — if you can answer all 5, you truly own this code!*
