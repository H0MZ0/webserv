# Webserv — Revised 42 Review (V2)

> Sources of truth: `subject.pdf` **and** `webserv correction.html` (the official defense grid).
> Only real, impactful findings are kept. Each one was re-checked against the actual code.

---

## 0. Correction to the previous review (I/O error handling)

The grid says: *"if an error is returned, the client is removed"* and *"checking only -1 or 0 values is not enough, both should be checked"*.

So the earlier "don't close on -1, retry" advice was **wrong**. The current code is **correct**:
- `handleClientRead` checks `>0`, `==0`, and `==-1`.
- `sendHeaders` / `sendBodyChunk` check `>0` and `<=0` (covers both `0` and `-1`).
- On any socket error or `0`, the client is dropped via `closeClient()`.

This matches the grid exactly. Do **not** add retry/recovery logic here.

---

## 1. Read/write multiplexing (A1) — defense explanation, NOT a code change

Grid: *"the select() (or equivalent) … should check file descriptors for read and write AT THE SAME TIME."* This whole section is **verbal** (*"Ask the group… Ask them to show you the code"*).

**This is about architecture, not every fd.** The rule means: one single `select`/`poll`/`epoll` call, in the main loop, that can report read-ready fds **and** write-ready fds in the same call. It does **not** mean every client fd must be armed for read+write at all times — doing that is actually wrong, because a TCP socket is almost always writable, so a permanent `EPOLLOUT` makes `epoll_wait` return instantly every loop → 100% CPU spin.

**The code is fine here.** There is one `epoll` instance and one `epoll_wait` in the main loop. At any moment some client fds are armed `EPOLLIN` (reading) and others `EPOLLOUT` (writing), plus listen sockets and CGI pipes — so a single `epoll_wait` does watch read and write together. Switching a fd from `EPOLLIN` to `EPOLLOUT` with `EPOLL_CTL_MOD` is the standard, correct pattern (nginx does the same).

**Action:** do not change this. **Prepare the spoken explanation:** *"One epoll, main loop, watches read fds and write fds in the same call; we toggle each fd's interest by connection state to avoid the writable busy-loop."* If the team cannot explain this, the grid lets the evaluator stop. The only real bug connected to the toggle is **B6**.

---

## 2. CRITICAL — crash / undefined behavior (real grade-0 risk)

The grid: *"no segfault, no other unexpected, premature, uncontrolled or unexpected termination of the program, else the final grade is 0."*

### A3 — A normal request can terminate the whole process
Request handling has **no `try/catch`** between the epoll loop and the response builder.
- `HttpResponse.cpp:121` (`handleGet`, CGI branch): `fullPath.substr(fullPath.find_last_of("."))`. If the file exists, is executable, and its path has no `.` (e.g. `root /var/www;` + `GET /cgi/run`), `find_last_of` returns `npos` and `substr(npos)` throws `std::out_of_range`.
- `nonblocking()` (`startConnection.cpp`) throws if `fcntl` fails on an accepted client.
- Any `std::bad_alloc` / `std::out_of_range` from parsing or response building.

In every case the exception unwinds through `startConnection` → `startListenSocket` → `main`'s `catch` → **the server exits while serving clients**. That is a premature termination = grade 0.
**Fix:** guard `find_last_of` against `npos`, and wrap the per-client work (`handleClientRead` / `setMapResponse` / response build) in a `try/catch` that drops the client instead of the process.



---

## 3. MAJOR FUNCTIONAL FAILURES

### B1 — POST body never reaches the CGI (mandatory CGI POST broken)
The request body is streamed to a disk file (`_request.getBodyFilePath()`), but `CGI::_body` is never filled — `HttpResponse.cpp:212` `setRequestBody(...)` is commented out and `CGI` has no method to feed that file. `writeBodyChunk()` sees an empty `_body` and immediately closes the CGI's stdin, while `CONTENT_LENGTH` is set to the real request length. **Every POST to a CGI gets empty stdin.** The grid explicitly tests CGI with GET *and* POST.
Related: in the **GET** CGI path the input pipe is never registered with epoll at all (only POST registers it). Once the body plumbing is fixed, that pipe **must** be driven from epoll `EPOLLOUT` (writing it directly would be an off-select write).
**Fix:** stream the body file into the CGI stdin via the epoll-registered write pipe, for both GET and POST.

### B2 — A correct CGI can return `502 Bad Gateway` (waitpid race)
`cgi.cpp:55-58`: EOF on the CGI stdout pipe does not mean the child has exited. `isDone()` is called once with `WNOHANG`; if the child is not reaped yet, `_exitStatus` stays `-1`, and `generateCgiResponse` (`HttpResponse.cpp:390`) maps `getExitStatus() != 0` to `502`. Valid CGI output then intermittently returns 502.
**Fix:** do a bounded blocking `waitpid` after EOF before judging the exit status.

### B3 — FD reuse cross-talk when a client dies during CGI (breaks siege)
`closeClient()` (`utils.cpp:17-31`) and the idle-timeout branch (`clientRead.cpp:24-30`) close the client fd and erase the map entry but do **not** erase the CGI pipe fds from `cgiToClient`. The `ClientInfo` destructor closes the pipes, so those fd numbers are freed and reused by the next `accept()`. The stale `cgiToClient` entry then routes the **new** client into `processCgiEvent`, whose guard does `close(event_fd)` — closing a brand-new client's socket. Under siege with CGI this kills live connections and drops availability below 99.5%.
**Fix:** in one place, when tearing down a client that has a CGI: erase both `cgiToClient` entries, kill+reap the child, then close.

### B4 — Zombie CGI processes under the error-CGI test
`killCGI()` (`cgi.cpp:233-239`) calls `waitpid(_pid, NULL, WNOHANG)` immediately after `SIGKILL`. Right after the signal the child is usually not reaped yet, so `WNOHANG` returns 0 and the process is **never reaped again** (the timeout path does not loop). The grid tests CGIs with infinite loops / errors; repeated kills accumulate defunct processes.
**Fix:** after `kill`, reap with a short blocking `waitpid` (loop until reaped).

### B5 — Partial `send()` of the body loses data (file corruption)
`clientWrite.cpp:22-59` (`sendBodyChunk`): each call reads a fresh chunk from the file, then `send()`s it. On a partial write (`bytes_sent < bytes_read`, normal under load) it advances `resp_read` by `bytes_sent` only, but the file read pointer already moved by the full chunk. The unsent bytes are **permanently lost** → truncated/corrupted downloads. This breaks the grid item *"upload a file and get it back"* for any non-trivial file or slow client.
**Fix:** keep an in-memory pending buffer; only read the next file chunk after the current one is fully sent.

### B6 — Re-entrant double-CGI
While a CGI runs, the client fd is left armed `EPOLLIN`. If the client sends more bytes, `handleClientRead` runs again, `isFinished()` is still true, and `setMapResponse()` re-enters and starts a **second CGI / response** on the same `ClientInfo` (overwriting the running CGI's pipes). This is the one real toggle-related bug from A1.
**Fix:** while a client's CGI is in flight, stop watching that client for `EPOLLIN` (e.g. `EPOLL_CTL_MOD` to no events until the CGI finishes).

### B7 — Upload filename path traversal + missing upload dir
`handlePost` (`HttpResponse.cpp:251-270`) builds `destPath = uploadDir + "/" + _request.getUploadFilename()` with no sanitization. A multipart `filename="../../etc/x"` writes outside the upload store. Also, a configured `upload_store` directory is never created (only `root/uploads`, the temp dir, is `mkdir`'d), so uploads to it fail with 500.
**Fix:** strip any path components from the filename and verify the final path stays inside the upload dir; create the upload dir if missing.

---

## 4. HTTP / status codes
Grid: *"if any status code is wrong, don't give the related points."*

- **Redirect reason phrase missing.** Config accepts `301/302/303/307/308` (`Location.cpp:107`) but the status map only has `301/302/304` (`HttpResponseMime.cpp:51-53`). A configured `return 303|307|308 …` produces `HTTP/1.0 308 Unknown Status`. The grid tests "try a redirected URL". Add `303/307/308` (303 → "See Other", 307 → "Temporary Redirect", 308 → "Permanent Redirect").
- **`client_max_body_size` unit bug.** `Server.cpp:131-141`: the `G`/`g` branch is a standalone `if`, not chained into the `else if` ladder, so any `G` suffix throws "Invalid unit". Also a negative value (`strtol` → `long`) times the multiplier is assigned to `size_t`, silently disabling the limit. `M`/`K` work. The grid's body-limit test passes only if the config avoids `G` and negative values.
- Minor: an unsupported HTTP version returns `400` instead of `505` (`HttpRequest.cpp:198-203`). Low impact; fix if quick.

---

## 5. Build / defense safety

- **A6 — Remove `-fsanitize=address` from `CXXFLAGS`.** The grid checks leaks externally with valgrind/leaks. ASan changes the binary and, more importantly, calls `abort()` when it detects a memory error (e.g. the fd-reuse use-after-free in B3) — that abort during the defense counts as a Crash → grade 0. Keep ASan only in an optional `debug` target.
- **A5 — Optional: remove the only `errno` use.** `startConnection.cpp:73` checks `errno == EINTR` after `epoll_wait`. The grid's 0-trigger is errno after *read/recv/write/send*, and `epoll_wait` is none of those, so this is **not** a literal violation — but it is the only `errno` in the project. Detecting shutdown via the global flag instead removes any doubt. Low priority.

---

## 6. Grid summary

| Grid check | Status | Cause |
|---|---|---|
| select/poll watches read+write together | ✅ explain verbally | A1 — architecture is correct, must be defended, not changed |
| socket I/O error → client removed; -1 and 0 checked | ✅ | compliant (section 0) |
| no segfault / premature exit | ❌ grade-0 risk | A3 (uncaught exception), A6 (ASan abort) |
| no hanging connection | ✅ | Fixed (was A4 uninitialized) |
| siege ≥99.5%, run indefinitely | ❌ | B3 (with CGI) |
| no leak / memory not growing | ❌ | B3 (fd reuse), B4 (zombies) |
| CGI works with GET and POST | ❌ | B1 (POST stdin empty), B2 (false 502) |
| upload a file and get it back | ❌ | B5 (truncation), B7 (traversal / missing dir) |
| correct status codes | ⚠️ | section 4 (redirect phrases, body-size unit) |

---

## 7. Fix order (highest leverage first)

1. **A3** — `try/catch` around per-client handling + guard `find_last_of`. Removes the grade-0 crash risk.
2. **One unified client teardown** — when closing a client that has a CGI: erase both `cgiToClient` entries, kill **and blocking-reap** the child, then close. Fixes **B3, B4, and the idle-timeout leak** together.
3. **B1** — feed the POST/GET body file into the CGI stdin through the epoll-registered write pipe. Restores mandatory CGI POST and avoids any off-select write.
4. **B6** — stop watching the client for `EPOLLIN` while its CGI runs.
5. **B5** — pending-buffer for partial body sends.
6. **B2** — reap before judging CGI exit status.
7. **A6** (drop ASan from default flags), **section 4** (redirect status phrases + body-size unit), **B7** (sanitize upload filename), **A5** (optional).
8. **A1** — no code change; rehearse the spoken explanation.

### Reviewer's note
The architecture (one epoll loop, body streamed to disk, state-machine parser) is sound. Almost every critical item has one of two root causes: request handling is not exception-safe, and there is no single authoritative "destroy this client and everything attached to it" routine. Fix those two and the bulk of the list collapses with them.
