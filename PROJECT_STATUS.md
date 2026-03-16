# Webserv Project Status & Todos

## 1. General Architecture & Networking (The Core)
**Status:** Missing / Incomplete
*   **Multiplexing Engine:** The project lacks a central `epoll()`, `poll()`, `kqueue()`, or `select()` event loop. Without this, the server cannot handle multiple clients simultaneously without blocking.
*   **Non-Blocking I/O:** All sockets (server listening sockets, client accept sockets) must be set to non-blocking using `fcntl(fd, F_SETFL, O_NONBLOCK)`. 
*   **Connection State Machine:** Need a `Client` or `Connection` class to track the state of each active socket (reading request, writing response, waiting for CGI).
*   **Timeouts:** The main loop needs to track the last activity timestamp for each connection and drop idle connections to prevent resource exhaustion (e.g., Slowloris attacks).

## 2. Configuration (`src/config/`)
**Status:** Partially Implemented
*   **Location Directives:** Make sure `location` blocks fully support all requirements: `autoindex` (directory listing), `return` (redirections), `cgi_pass` (associating extensions like `.py` with CGI execution), and upload directories.
*   **Validation:** Prevent port collisions. If two server blocks listen on the same IP and port, they must have unique `server_name`s.

## 3. HTTP Processing (`src/http/`)
**Status:** Partially Implemented
*   **Chunked Transfer Encoding:** The HTTP request parser must support `Transfer-Encoding: chunked`. This is mandatory for HTTP/1.1 servers.
*   **Asynchronous File Serving:** Currently, `HttpResponse` buffers whole files into a string (`_body`). For large files (e.g., high-res videos), this will crash the server from Out-Of-Memory. Files must be read iteratively in small chunks and sent when the socket is writable (`EPOLLOUT` / `POLLOUT`).
*   **File Uploads:** Need logic to handle `multipart/form-data` or raw bodies, writing them directly to disk chunk-by-chunk instead of keeping them in memory.

## 4. Session Handling (`src/cgi/Session`)
**Status:** Partially Implemented
*   **Memory Leaks:** The session expires logic relies on a `cleanup()` method. This must be called periodically by the main event loop, otherwise expired sessions will pile up and leak memory.

---

## 🛑 YOUR PART: CGI Module (`src/cgi/`)
**Status:** Needs fixes and optimization for non-blocking capabilities

I have reviewed your `CGI.cpp` and `CGI.hpp` implementation. Here are all the problems, bugs, and missing features you need to fix for your part:

### 1. File Descriptor Leaks on Fork Failure
In `startCGI()`, if `fork()` fails (`_pid == -1`), the function immediately returns `false`. However, the pipes you created in `_setupPipes()` are **never closed**. 
*   **Fix:** Call your `_closePipes()` (or close the 4 FDs manually) right before returning `false` if `fork()` fails.

### 2. Blocking/Error Handling Bug in `readOutputChunk()`
In `readOutputChunk()`, you do a `read()` on the output pipe. When a pipe is non-blocking, if there is no data ready yet, `read()` returns `-1` and sets `errno` to `EAGAIN` or `EWOULDBLOCK`. Currently, you return `-1` to the caller, which the event loop will interpret as a fatal error, destroying the CGI process prematurely.
*   **Fix:** Add `if (bytes == -1 && (errno == EAGAIN || errno == EWOULDBLOCK)) return 0;` to indicate 0 bytes were read but no error occurred.

### 3. O(N^2) Performance Bottleneck in `writeBodyChunk()`
When you successfully write a chunk of the `_body` string to the CGI process, you do `_body.erase(0, bytes)`. Erasing from the beginning of a `std::string` requires shifting all remaining characters in memory. For a 50MB file upload, this will freeze the server's CPU.
*   **Fix:** Do not mutate the string. Instead, add a `size_t _bodyOffset = 0` member variable to your class. Write from `_body.c_str() + _bodyOffset`, and increment `_bodyOffset += bytes` upon success.

### 4. Premature Task Completion (`isDone`)
Your `isDone()` relies solely on `waitpid`. If the CGI child process exits quickly, `isDone()` returns true. However, there might still be 65KB of output data sitting in the OS pipe buffer waiting to be read by `readOutputChunk()`. If you kill the CGI object just because the child exited, you will lose the HTTP response tail.
*   **Fix:** You shouldn't consider the CGI transaction completely finished until `read()` on the output pipe returns exactly `0` (EOF), meaning the pipe has been fully drained.

### 5. Blocking `waitpid()` in `killCGI()`
In `killCGI()`, you send `SIGKILL` and then immediately call `waitpid(_pid, NULL, 0);`. The `0` parameter means it is a **blocking** wait. A non-blocking server must never block.
*   **Fix:** Remove the blocking `waitpid`. After `kill(_pid, SIGKILL)`, let the standard `isDone()` (which should be using `WNOHANG`) organically reap the zombie process on the next event loop iteration.

### 6. Strict Header Parsing Bug (`parseOutput`)
When you parse CGI headers, you search for `: ` (colon followed by a space) using `line.find(": ");`. 
Standard HTTP/CGI headers can look like `Content-Type:text/html` (no space). Your parser will fail to recognize valid headers without spaces and mistakenly treat them as part of the body.
*   **Fix:** Search for just `":"`, and then trim any leading spaces from the resultant value string.

### 7. CGI Environment Variable Compliance (RFC 3875)
Your `PATH_INFO` and `SCRIPT_NAME` logic is flawed. If a client requests `/cgi-bin/script.py/extra/path`, your code sets both `SCRIPT_NAME` and `PATH_INFO` to the exact same string.
*   **Fix:** `SCRIPT_NAME` should strictly map to the script location (e.g., `/cgi-bin/script.py`), and `PATH_INFO` should map to the trailing directory info (`/extra/path`).

### 8. Cannot Execute Compiled Binaries (C/C++ CGI)
In `_executeChild()` and `startCGI()`, it seems you rely heavily on an `_interpreterPath` (like `/usr/bin/python3`). If someone writes a CGI script in compiled C++ (which has no interpreter), your code will fail to execute it.
*   **Fix:** If the `_interpreterPath` is empty, just pass the script path directly into `execve()` as the primary executable (`execve(scriptPath, {scriptPath, NULL}, env)`).
