# Webserv — Strict 42 Code Review

> Reviewer role: 42 evaluator. Reference: `subject.pdf` (Webserv v24.0).
> Verdict at a glance: **The project compiles cleanly with `-Wall -Wextra -Werror -std=c++98`, but it currently contains several auto-fail-class issues** (uninitialized member → UB, an uncaught exception that crashes the server on a trivial request, I/O performed without `poll`/epoll readiness for CGI, and data loss on partial `send`). These must be fixed before this passes a defense.

---

## 0. Build & Submission

| Item | Status | Note |
|---|---|---|
| Compiles with `c++ -Wall -Wextra -Werror -std=c++98` | ✅ | Verified, no warnings. |
| Makefile rules `all clean fclean re $(NAME)` | ✅ | Present. |
| No unnecessary relinking | ⚠️ | Per-`.o` rule is fine, **but there is no header dependency tracking**. Editing any `.hpp` does *not* trigger recompilation → stale/incoherent binaries during defense edits. |
| Mandatory flags only | ❌ | `CXXFLAGS` hard-codes **`-fsanitize=address`**. The subject mandates exactly `-Wall -Wextra -Werror` (+ `-std=c++98`). ASan changes runtime behavior, aborts the process on error (violates "must never crash/terminate unexpectedly" during evaluation), and is not portable. Move it to a separate `debug` target. |
| README.md requirements | ❌ | First line is **not** the mandated italic `*This project has been created as part of the 42 curriculum by <login>*`. The file is a CRLF-encoded directory tree referencing a foreign path (`/home/hakader/Desktop/webserv/`) and `correction.txt`/`en.subject.pdf` that are not in this repo. Missing **Description**, **Instructions**, **Resources + AI usage** sections. This alone fails Chapter V. |

---

## 1. Critical Bugs (defense-blocking / "grade 0" class)

### C1 — `ClientInfo::is_cgi_running` is never initialized (Undefined Behavior)
`src/webserver.hpp:64-82`. The default constructor initializes `selected, cltime, resp_read` but **not `bool is_cgi_running`**. The copy constructor and `operator=` also never touch it.
- A fresh client has a garbage `is_cgi_running`. If it reads "true", `setMapResponse()` skips the `EPOLLOUT` `EPOLL_CTL_MOD` (`clientRead.cpp:61`) → **the client hangs forever** and `checkTimeouts()` calls `cgi.checkTimeout()` on a CGI that never started.
- This is non-deterministic UB and directly violates "must not crash / behave unexpectedly".
**Fix:** initialize `is_cgi_running(false)` in every constructor and copy it in `operator=`.

### C2 — Uncaught `std::out_of_range` crashes the whole server (GET on a CGI location with no `.` in path)
`HttpResponse.cpp:121` (`handleGet`):
```cpp
std::string ext = fullPath.substr(fullPath.find_last_of("."));
```
If the path has no `.`, `find_last_of` returns `npos`, `substr(npos)` **throws `std::out_of_range`**. `handleGet` is called from `buildResponse()` → `setMapResponse()` → `handleClientRead()` and **no frame has a try/catch**. The exception unwinds out of `startConnection()` to `main`’s catch, and the **server exits**. A single request like `GET /cgi-bin/sub` kills the server → grade 0.
(`handlePost` is guarded by `_isCgiFile` first; the GET path is not.)
**Fix:** guard `find_last_of(".")` against `npos`; wrap request handling in `try/catch` so no request can ever terminate the process.

### C3 — Reading/Writing CGI pipes without poll readiness + missing `chdir`
- `HttpResponse.cpp:137` (`handleGet`) calls `cgi.writeBodyChunk()` **immediately after `startCGI()`**, performing a `write()` on the input pipe **before any epoll readiness event**, and in `handleGet` the write fd is **never registered with epoll at all**. The subject is explicit: *"You must never do a read or a write operation without going through poll() … Calling read/recv or write/send on these descriptors without prior readiness will result in a grade of 0."*
- `CGI::_executeChild()` never `chdir`s into the script's directory. Subject: *"The CGI should be run in the correct directory for relative path file access."* Requirement not met (and `chdir` is in the allowed function list precisely for this).
**Fix:** drive the CGI input pipe exclusively from `EPOLLOUT` events (as `handlePost` partially does), register it in epoll for GET too, and `chdir` to `dirname(scriptPath)` in the child before `execve`.

### C4 — Data loss on partial `send()` of the response body
`clientWrite.cpp:22-59` (`sendBodyChunk`): every call reads a *fresh* chunk from the file (`client.file.read(...)`, `gcount()`), then `send()`s it. On a partial write (`b_sent < b_send` — normal under load/slow clients), it advances `resp_read` by `b_sent` but the **file read pointer already advanced by `b_send`**. The unsent `b_send - b_sent` bytes are **permanently lost** → truncated/corrupted downloads for any non-trivial file. This will fail visibly with large files or `siege`.
**Fix:** keep an in-memory pending buffer; only refill from the file when the pending buffer is fully flushed; on partial send, retain the remainder.

### C5 — Closing the connection on `send()`/`recv()` EAGAIN (fails stress test)
`clientWrite.cpp:14` and `:46`: `else if (bytes_sent <= 0) { ... closeClient(); }`. Under `siege`/stress the socket send buffer fills and `send()` returns `-1` (EWOULDBLOCK). The code treats this as a fatal error and **closes mid-response**. Same shape in `clientRead.cpp:90` for `recv() == -1`. This violates *"Your server must remain available at all times"* and *"a request should never hang … server must remain operational"*. (You correctly do **not** read `errno`; the bug is the *policy*: `-1` must mean "not ready, retry on next event", not "close".)
**Fix:** on `-1`, return and wait for the next `EPOLLOUT`/`EPOLLIN`; only close on `0` (peer closed) or a definitive condition.

### C6 — File-descriptor / `cgiToClient` cross-talk after early client close (fd reuse)
`utils.cpp:closeClient()` and `clientRead.cpp` / `checkTimeouts()`: when a client disconnects or idle-times out **while a CGI is running**, `closeClient()` only `close()`s the client fd and erases the map entry. It does **not** `EPOLL_CTL_DEL` the CGI pipe fds, does **not** erase their `cgiToClient` entries, and does **not** kill/reap the CGI before the fd numbers are freed.
- The CGI pipe fd numbers are then reused by the next `accept()`. The stale `cgiToClient` mapping routes a brand-new client socket into `processCgiEvent()` → **wrong handler on a live connection**, and `processCgiEvent`’s self-heal path then `close()`s a **reused fd** belonging to another client. Classic fd-reuse corruption under load.
- The idle-timeout branch in `checkTimeouts()` (`clientRead.cpp:24-30`) closes the client without checking `is_cgi_running` for the **write** pipe path.
**Fix:** centralize teardown: a `closeClient()` that, if a CGI is attached, `EPOLL_CTL_DEL`s both pipe fds, erases both `cgiToClient` entries, kills+reaps the child, then closes the client.

### C7 — CGI write-pipe leak on CGI completion / timeout
`server/cgi.cpp`:
- `processCgiEvent()` EPOLLIN/EOF branch removes only `event_fd` (the read pipe). If the child exits while the **write** pipe is still registered with leftover body (e.g. script ignores stdin), the write fd is never `EPOLL_CTL_DEL`’d nor erased from `cgiToClient`. epoll keeps firing `EPOLLOUT` on a pipe whose reader is dead; `write()` fails, `writeBodyChunk()` returns `0` (not `-1`), so the cleanup branch never runs → **busy loop + fd leak**.
- `handleCGITimeout()` (`cgi.cpp:3-31`) likewise cleans only the read fd; the POST write pipe leaks from epoll and `cgiToClient`.
**Fix:** on CGI finalize/timeout, unconditionally tear down *both* pipe fds.

---

## 2. Forbidden / Out-of-list Functions

The subject's allowed external-function list does **not** include the following, all of which are used:

| Function | Location | Severity |
|---|---|---|
| `mkdir()` | `HttpRequest.cpp:118` | ❌ Not in allowed list. Create dirs via allowed means or require pre-existing dirs. |
| `std::rename()` | `HttpResponse.cpp:270` | ❌ Not in allowed list (upload move). |
| `std::remove()` | `HttpResponse.cpp:305` (DELETE), `HttpRequest.cpp:145`, `utils.cpp:28` | ❌ Not listed. `unlink` isn’t listed either — DELETE is a known subject gray area; be ready to justify, but `rename`/`mkdir` are clearly avoidable. |

`strftime`/`localtime`/`time` (logs) and `inet_addr` are commonly tolerated, but a strict corrector may question anything outside the list — be prepared to defend each. **Action:** raise these with the team; at minimum eliminate `mkdir`/`rename`.

---

## 3. Logic & Architecture

- **L1 — epoll never monitors read and write simultaneously.** Clients are registered `EPOLLIN`, then switched to `EPOLLOUT` only (`clientRead.cpp:61-66`). Subject: *"poll() (or equivalent) must monitor both reading and writing simultaneously."* Strict correctors check this explicitly. Register `EPOLLIN | EPOLLOUT` and act per state.
- **L2 — `parsMaxBody` `G` suffix always throws.** `Server.cpp:131-141`: the `G`/`g` branch is a standalone `if`, not chained into the `else if` ladder, so a `G` unit falls through to the final `else throw "Invalid max body size unit"`. `client_max_body_size 1G;` is rejected. Also the size/overflow guard is commented out, and `default.conf` sets `10737418240000` (~10 TB) → effectively no body limit; `long * multiplier` can overflow.
- **L3 — Upload path traversal & missing dir.** `handlePost` builds `destPath = uploadDir + "/" + _request.getUploadFilename()` with **no sanitization** — a multipart `filename="../../etc/x"` writes outside the upload store. Also `upload_store` directory is never created (only `root/uploads` gets `mkdir`) → `rename` fails with 500 for a configured `upload_store`. Strip path components from the filename; validate the destination stays under the upload dir.
- **L4 — `handleGet` CGI ignores file extension.** Any file under a `cgi_pass` location is executed (no `_isCgiFile` check, unlike POST). `GET /cgi/style.css` is run as a CGI. Combined with C2 this is also a crash vector.
- **L5 — `nonblocking()` throws from `handleNewConnection` with no handler.** A single `fcntl` failure on one accepted client propagates out and **terminates the server**. Resilience violation — handle per-client and continue.
- **L6 — `accept()` storm on fd exhaustion.** `handleNewConnection`’s `while(1)` breaks on any `accept() < 0`. On `EMFILE` (fd table full under stress) it breaks but the listen socket stays level-triggered readable → tight CPU spin. Needs a backpressure strategy.
- **L7 — Host binding via `inet_addr` only.** `startConnection.cpp:139`: `host localhost;` → `inet_addr` returns `INADDR_NONE` → bind fails. `getaddrinfo` is allowed and intended here. Also a **debug `std::cout << address.sin_addr.s_addr`** is left in (`:140`).
- **L8 — CGI output fully buffered in memory** (`CGI::_rawOutput`) with no cap → memory-exhaustion DoS via a large CGI response. Subject stresses resilience.
- **L9 — `signalHandler` is not async-signal-safe.** It calls `std::cout`/`std::endl` (iostream + locale + potential malloc) from a signal handler — UB. Only set the `volatile sig_atomic_t`-style flag in the handler.
- **L10 — epoll/CGI timing.** `epoll_wait` timeout is 5000 ms while CGI timeout is 2 s; with no other activity the CGI timeout can be honored ~5 s late. Lower the wait or use a computed timeout.

---

## 4. HTTP/1.0 Conformance

- ✅ Response forced to `HTTP/1.0` with `Connection: close`, reason phrases via status map, default error pages generated, chunked requests un-chunked to disk (matches the subject’s CGI/EOF expectation), `..` traversal checked **after** percent-decoding (good).
- ⚠️ **Wrong status codes:** unsupported HTTP version → `400` (should be `505`); a malformed request line → `400` is fine, but unknown method returns `501` while `_handleRequestLine` also rejects → consistent enough, document it.
- ⚠️ **`feed()` first-byte filter** rejects anything whose first char isn’t `A–Z` (`HttpRequest.cpp:521-528`). A leading CRLF (RFC-tolerated) or lowercase yields `400`. Acceptable but overly strict; be ready to justify vs. NGINX.
- ⚠️ **Percent-decoding** does not validate hex (`%zz` → NUL injected) and `%` in the last 1–2 chars is left literal. No URL canonicalization; encoded NUL/odd sequences should be rejected with `400`.
- ⚠️ **`_loadErrorPage` body for 304/204**: `handleDelete` 204 sets `Content-Length: 0` (acceptable); ensure no body is ever appended for 204/304.

---

## 5. Code Quality / C++98 / Orthodox Canonical Form

- **OCF incomplete.** `Server`, `Location`, `Session`, `HttpResponse` do not provide the canonical 4 (default + copy ctor + copy assignment + dtor). `HttpResponse` holds references (`Server&`, `std::map&`) so its implicit copy is a shallow ref-copy trap — explicitly `private`-delete copy or make it non-copyable. `HttpRequest` and `CGI` are the only OCF-correct classes.
- **`ClientInfo::operator=` is broken/non-idiomatic:** signature is `operator=(ClientInfo&)` (must be `const ClientInfo&`), no self-assignment guard, and it silently drops `selected`, `cgi`, `file`, `is_cgi_running`. This is the root of C1.
- **Lifetime fragility:** `ClientInfo` stores `Server*` into `std::vector<Server> servers` owned by `main`. It works only because `servers` is never reallocated after `startListenSocket`. Document/lock this invariant or store indices.
- **Double-ownership of the temp body file:** `setMapResponse` passes `HttpRequest` **by value** into `HttpResponse`; both copies share `_bodyFilePath`. It is currently safe only because `_abortBodyFile()` deletes solely when `_bodyFile.is_open()`. One refactor away from deleting a file another object still needs. Make body-file ownership explicit (move/transfer semantics).
- **Dead code / comments:** commented `path` members, `// why` blocks, leftover debug print, `test.a` binary committed under `www/cgi-bin/`. Clean before defense.
- **Magic numbers:** `events[12]`, `for (fd = 3; fd < 1024)`, hard-coded timeouts. Name them.
- **Header include hygiene:** `webserver.hpp` is included transitively into config headers creating a tight include cycle; `HttpResponse.cpp` includes `<cerrno>` unused.

---

## 6. Memory & FD Hygiene

- `CGI::_envToArray` leaks all prior `new char[]` allocations if a later `new` throws (OOM path). Minor but real.
- Temp body files (`.tmp_body_<ptr>.bin`) are removed by `closeClient`/destructor only on specific paths; error-after-close paths can leave files on disk. With C6, the cleanup is also skipped on early disconnect during CGI.
- `_executeChild` closes fds `3..1024` blindly — fine on 42 VMs, but ASan/leak tooling and high `ulimit -n` make this brittle.
- Sessions: `cleanup()` is called every loop and on timeout — OK; map grows otherwise but bounded by expiry.

---

## 7. Additional Findings — UB, Incorrect Logic, Dead/Unneeded Logic

### 7a. Undefined Behavior
- **UB1 — `g_server_running` is a plain `bool` mutated from a signal handler** (`main.cpp:9`). Reading it in the `while` loop without `volatile sig_atomic_t` is UB (compiler may cache it in a register → server never stops on `SIGINT`). Combine with **L9**: `signalHandler` also calls `std::cout`/`std::endl` (non-async-signal-safe → UB).
- **UB2 — `map[fd]` operator[] in `handleClientRead`** (`clientRead.cpp:74-78`). If an event ever fires for an fd not in `map`, `operator[]` **default-constructs a `ClientInfo`** whose `is_cgi_running` is uninitialized (see C1) and proceeds → UB. Use `find()` and bail if absent.
- **UB3 — `Location::parsPath` does `locationPath[0]`** (`Location.cpp:16`) and `HttpResponse::handleGet` does `fullPath[fullPath.length()-1]` (`:156`) without empty-string guards. `std::string::operator[](0)` on an empty string is UB in C++98. Currently masked by the tokenizer never emitting empty tokens — one tokenizer change away from UB.
- **UB4 — percent-decode injects NUL / garbage** (`HttpRequest.cpp:92`): `strtol` of a non-hex pair (`%zz`) yields `0` → embedded NUL in the path string used for `stat`/`open`. Not a crash but undefined-content behavior; reject malformed escapes with `400`.

### 7b. Incorrect Logic (wrong results, not crashes)
- **IL1 — POST body is NEVER delivered to the CGI.** The request body is streamed to a disk file (`_request.getBodyFilePath()`), but `CGI::_body` is never filled (`HttpResponse.cpp:212` `setRequestBody` is commented out, and `CGI` has no API to stream the file). `writeBodyChunk()` sees an empty `_body`, immediately closes the CGI stdin, so **every POST CGI receives empty input** while `CONTENT_LENGTH` is non-zero → the script blocks or mis-parses. This is the "POST problem" from the git log and is a core mandatory-feature failure.
- **IL2 — CGI success reported as `502 Bad Gateway` (race).** In `processCgiEvent` (`cgi.cpp:55-58`), EOF on the CGI stdout pipe ≠ child has exited. `isDone()` is called once with `WNOHANG`; if the child hasn't been reaped yet, `_exitStatus` stays `-1`, and `generateCgiResponse` (`HttpResponse.cpp:390`) treats `getExitStatus() != 0` as `502`. A perfectly correct CGI then returns 502 intermittently. Reap with a bounded blocking `waitpid` after EOF before judging exit status.
- **IL3 — Reentrancy: client stays `EPOLLIN` while its CGI runs.** When a CGI starts, the client fd is left registered for `EPOLLIN` (no `EPOLL_CTL_MOD`). If the client sends more bytes or closes during CGI execution, `handleClientRead` runs again: extra bytes make `isFinished()` true again → `setMapResponse()` is re-entered → **a second CGI/response is spawned for the same client** (fd/`cgiToClient` chaos); a close triggers C6. Disable the client in epoll while its CGI is in flight.
- **IL4 — `killCGI()` can leave a zombie** (`cgi.cpp:233-239`): `waitpid(_pid, NULL, WNOHANG)` right after `SIGKILL` often returns `0` (not yet reaped) → defunct process accumulates under stress. Use a short blocking reap after `kill`.
- **IL5 — Idle-timeout path bypasses cleanup** (`clientRead.cpp:24-30` / `checkTimeouts`): it does raw `close()` + `map.erase()` instead of `closeClient()`, so it **leaks the on-disk temp body file** and (if a CGI is attached) the epoll/`cgiToClient` entries. Inconsistent teardown — same root cause as C6.
- **IL6 — Multipart envelope math is fragile** (`HttpRequest.cpp:403-417`): `_epilogueLength` hard-codes `\r\n--<boundary>--\r\n`. Clients that omit the trailing `\r\n`, or send more than one part, yield an off-by-N body → **uploaded file truncated or padded**. Only the first part is treated as payload.
- **IL7 — `client_max_body_size` accepts negatives / overflows** (`Server.cpp:145`): `long size` (no sign check, guard commented out) × multiplier assigned to `size_t` → `-1` becomes `SIZE_MAX` (no limit). `G` suffix also always throws (see **L2**).
- **IL8 — Duplicate `Connection` header possible**: `_applyCgiHeaders` copies arbitrary CGI headers into `_headers`; `generateFinalResponse` then unconditionally appends `Connection: close`. A CGI emitting `Connection:` produces two conflicting headers.

### 7c. Unnecessary / Dead / Redundant Logic
- **DL1 — Dead branch in `writeBodyChunk`** (`cgi.cpp:183-191`): after `else if (bytes < 0) return 0;`, the later `if (_body.empty() || (bytes < 0))` can never see `bytes < 0` — unreachable. Worse, returning `0` (not `-1`) on a write error means the EPOLLOUT cleanup never runs → busy-loop/leak (mechanism behind C7).
- **DL2 — `_parse()` BODY state: `erase` then `clear`** (`HttpRequest.cpp:351-352`): `_internalbuffer.erase(0, toWrite)` immediately followed by `_internalbuffer.clear()` — the `erase` is dead, and the unconditional `clear()` silently discards any bytes beyond the body.
- **DL3 — `sethttpversion()` is dead** : `generateFinalResponse` hard-sets `_httpversion = "HTTP/1.0"` (`HttpResponse.cpp:321`), so the setter never affects output. Remove it.
- **DL4 — `HttpResponse` takes `HttpRequest` by value** (`HttpResponse.hpp:57`), copying the whole request (twice, with the temp-file-path aliasing hazard from §5) for no reason. Pass `const HttpRequest&`.
- **DL5 — Session + `/dev/urandom` on every request** (`clientRead.cpp:50-54`): `startSession()` opens `/dev/urandom` and builds a `Set-Cookie` for *every* response, including 404s and static images. Sessions/cookies are **bonus**; running this unconditionally on the mandatory path is wasted I/O per request and pollutes static responses with cookies.
- **DL6 — `feed()` return value ignored** (`clientRead.cpp:78`): the bool result is discarded; `isFinished()`/`hasError()` are queried separately. Redundant API surface.
- **DL7 — Redundant body-size recheck** (`HttpResponse.cpp:195`) is acknowledged in its own comment ("already guaranteed by HttpRequest") — dead defensive code.
- **DL8 — Bare scope block in `readfile`** (`HttpResponseUtils.cpp:87-104`): a `{ ... }` with no control statement; confusing, serves no purpose.
- **DL9 — Multi-pair `error_page` rejected** (`Server.cpp:78-120`): `error_page 404 /a 500 /b;` throws. Only one path per directive is supported (multiple codes → one path works). Document or extend.

---

## 8. Prioritized Action List

**Must fix before defense (blocking):**
1. C1 — initialize `is_cgi_running` (and fix `ClientInfo` copy/assign). 
2. C2 — guard `substr(find_last_of("."))`; wrap all request handling in `try/catch`. 
3. C3 — never `write()`/`read()` CGI pipes without epoll readiness; register GET write pipe; add `chdir`. 
4. C4 — fix partial-`send` body data loss. 
5. C5 — don’t close on `send`/`recv` `== -1`; retry on next event. 
6. C6/C7 — unified CGI+client teardown (epoll DEL both pipes, erase `cgiToClient`, kill+reap, then close). 
7. IL1 — actually stream the POST body file into the CGI stdin (mandatory feature currently non-functional). 
8. IL3 — disable the client in epoll while its CGI is in flight (prevents double-CGI / reentrancy). 
9. UB1 — `volatile sig_atomic_t` flag + signal-safe handler (no `std::cout`). 
10. Forbidden funcs — remove `mkdir`/`rename` (and discuss `remove`).

**High:** IL2 (502 race — reap before judging exit), IL4 (zombie on kill), IL5 (idle path must use unified teardown), L1 (monitor read+write together), L2/IL7 (`G` unit + negative/overflow body-size), L3/IL6 (upload traversal + dir + multipart math), L5 (don’t throw from accept loop), README rewrite, drop `-fsanitize=address`.

**Medium:** DL1 (dead branch causing C7 loop), L4, L6, L7 (getaddrinfo + remove debug print), L8, IL8 (dup `Connection`), L9, OCF completion, Makefile header deps.

**Low:** DL2–DL9 (dead/redundant logic), UB3/UB4 (defensive guards), status-code accuracy (505), percent-decode validation, dead-code/test-artifact cleanup.

---

### Reviewer’s note (thought-partner)
The architecture (single epoll loop, streaming bodies to disk, state-machine request parser) is sound and the right shape for this subject — the failures here are concentrated in **lifecycle/teardown and the non-blocking I/O contract**, which is exactly where 42 correctors push hardest with `siege` and disconnect tests. Fix the C-series first; most of them share one root cause: there is no single, authoritative "destroy this client and everything attached to it" function. Build that one function well and C1/C6/C7 collapse together.
