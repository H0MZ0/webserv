# CGI Issues Check (May 17, 2026)

This file lists CGI-related problems verified in the current code, with why they matter and a concrete fix direction.

## Issue 1: `is_cgi_running` is uninitialized and not copied
Problem: `ClientInfo` leaves `is_cgi_running` uninitialized and copy/assign omit it.
Why: CGI state can be random, causing the server to skip switching the client to write mode or to run CGI cleanup on a non-started CGI.
Fix: Initialize `is_cgi_running` to `false` in every constructor and copy it in `operator=` (use `const ClientInfo&`).
Evidence: [src/webserver.hpp](src/webserver.hpp#L64-L84)

## Issue 2: GET CGI path can throw on missing extension
Problem: `handleGet` does `fullPath.substr(fullPath.find_last_of("."))` without checking for `npos`.
Why: A path with no dot throws `std::out_of_range` and can terminate the server.
Fix: Guard `find_last_of` and treat missing extensions as non-CGI or return 404/403.
Evidence: [src/http/HttpResponse.cpp](src/http/HttpResponse.cpp#L115-L123)

## Issue 3: GET CGI writes to stdin without EPOLLOUT and does not register the write fd
Problem: After `startCGI`, GET calls `cgi.writeBodyChunk()` directly and closes the write fd without registering it in epoll.
Why: This performs a `write()` without readiness and can block or violate the subject; it also bypasses proper nonblocking flow.
Fix: Register the CGI write fd for `EPOLLOUT` and write only when epoll signals it, or skip writing entirely for GET and close the fd after registering.
Evidence: [src/http/HttpResponse.cpp](src/http/HttpResponse.cpp#L127-L139)

## Issue 4: CGI child does not `chdir` to the script directory
Problem: `_executeChild` calls `execve` without changing the working directory.
Why: CGI scripts that rely on relative paths run in the wrong directory.
Fix: `chdir(dirname(_scriptPath))` in the child before `execve`.
Evidence: [src/cgi/CGI.cpp](src/cgi/CGI.cpp#L140-L149)

## Issue 5: CGI output pipe closes on `read()` error (EAGAIN)
Problem: `readOutputChunk` closes the read pipe on any `read()` error.
Why: `EAGAIN` is expected for nonblocking I/O; closing early truncates CGI output and ends the CGI flow incorrectly.
Fix: If `errno == EAGAIN || errno == EWOULDBLOCK`, keep the pipe open and return; only close on EOF or fatal errors.
Evidence: [src/cgi/CGI.cpp](src/cgi/CGI.cpp#L199-L213)

## Issue 6: CGI input pipe error handling never signals failure to epoll loop
Problem: `writeBodyChunk` returns `0` on `write()` errors and also closes the pipe when `bytes < 0`; `processCgiEvent` only cleans up on `-1`.
Why: EPOLLOUT stays registered and can busy-loop; fatal write errors are not propagated.
Fix: Return `-1` on fatal errors, return `0` on `EAGAIN`, and let `processCgiEvent` remove the write fd only on fatal errors.
Evidence: [src/cgi/CGI.cpp](src/cgi/CGI.cpp#L175-L195), [src/server/cgi.cpp](src/server/cgi.cpp#L45-L49)

## Issue 7: CGI teardown removes only the read fd
Problem: On timeout and on completion, the write fd is never removed from epoll or erased from `cgiToClient`.
Why: The write fd can keep firing `EPOLLOUT`, leak, or map to the wrong client after fd reuse.
Fix: On CGI finish or timeout, remove both read and write fds from epoll, erase both from `cgiToClient`, and close them.
Evidence: [src/server/cgi.cpp](src/server/cgi.cpp#L3-L13), [src/server/cgi.cpp](src/server/cgi.cpp#L52-L69)

## Issue 8: Client teardown does not clean up CGI state
Problem: `closeClient` only closes the client fd and erases the client entry; CGI pipes and `cgiToClient` are untouched. The idle-timeout path uses `close()` instead of `closeClient`.
Why: Stale CGI fds can be reused for new clients, causing cross-talk or unexpected closes.
Fix: Centralize teardown to remove CGI fds from epoll, erase both entries in `cgiToClient`, kill and reap the CGI, then close the client fd; call that from timeout paths.
Evidence: [src/server/utils.cpp](src/server/utils.cpp#L17-L29), [src/server/startConnection.cpp](src/server/startConnection.cpp#L19-L29)

## Issue 9: POST body is not delivered to CGI
Problem: `handlePost` passes `_request.getBody()` to CGI, but the request body is streamed to a temp file and `_body` is never populated.
Why: CGI receives an empty stdin even when `CONTENT_LENGTH` is non-zero.
Fix: Stream the temp body file into CGI stdin, or store small bodies in `_body` and write that; expose a `getBodyFilePath()` path to the CGI writer.
Evidence: [src/http/HttpResponse.cpp](src/http/HttpResponse.cpp#L209-L215), [src/http/HttpRequest.cpp](src/http/HttpRequest.cpp#L340-L353), [src/http/HttpRequest.hpp](src/http/HttpRequest.hpp#L72-L81)

## Issue 10: CGI exit status race can yield spurious 502
Problem: When the CGI stdout pipe hits EOF, the code calls `cgi.isDone()` once and then immediately builds the response using `getExitStatus()`.
Why: The child may not have exited yet, leaving `_exitStatus` at `-1`, which is treated as a failure.
Fix: After EOF, waitpid until the child exits (bounded wait), then generate the response.
Evidence: [src/server/cgi.cpp](src/server/cgi.cpp#L55-L65), [src/http/HttpResponse.cpp](src/http/HttpResponse.cpp#L385-L393)

## Issue 11: `killCGI()` can leave zombies
Problem: `killCGI` uses `waitpid(..., WNOHANG)` immediately after `SIGKILL`.
Why: The child may not be reaped, leaving a zombie under load.
Fix: Use a short blocking reap (or loop with a small timeout) after `SIGKILL`.
Evidence: [src/cgi/CGI.cpp](src/cgi/CGI.cpp#L237-L241)

## Issue 12: Client remains `EPOLLIN` while CGI is running
Problem: The client fd is left readable during CGI execution; only non-CGI paths switch to `EPOLLOUT`.
Why: Extra client data or disconnects can re-enter `handleClientRead`, starting a second CGI or racing cleanup.
Fix: When starting a CGI, `EPOLL_CTL_MOD` the client fd to disable `EPOLLIN` until CGI finishes, then restore.
Evidence: [src/server/clientRead.cpp](src/server/clientRead.cpp#L60-L66), [src/server/startConnection.cpp](src/server/startConnection.cpp#L88-L93)
