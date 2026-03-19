# CGI and Session (Bonus) Deep Dive

Here is a summary of the critical problems, edge cases, and vulnerabilities discovered in the CGI and Session modules of the `webserv` project.

## CGI Module (`CGI.cpp`)

1. **Strict Output Parsing Failure:**
   - The parser fails and returns empty responses if the CGI script doesn't output standard HTTP headers (`\r\n\r\n`). If a CGI script only outputs body content without headers, the current implementation cannot handle it correctly.

2. **Infinite Polling on Broken Pipes (`EPIPE`):**
   - Infinite polling can occur during `writeBodyChunk` when a broken pipe is encountered (`EPIPE`). The pipe file descriptor is not properly closed on fatal errors, causing the server to continually try to write to a broken connection.

3. **Blocking `waitpid` Call:**
   - The `killCGI` function uses a blocking `waitpid` call. If the child process becomes a zombie or hangs in a way that `waitpid` blocks indefinitely, it could hang the entire web server, breaking the non-blocking architecture requirement.

## Session Module (`Session.cpp` - Bonus)

1. **Insecure Session IDs:**
   - Session IDs are highly predictable and insecure because they rely on `std::rand()` seeded with `std::time(NULL)`. This makes session hijacking trivial, as an attacker can easily guess the random sequence based on the server's current time.

2. **Cookie Extraction Vulnerability:**
   - The cookie extraction logic has a substring matching vulnerability. For example, a malicious user could provide a cookie named `FAKESESSID=...`, which would incorrectly match the search for `SESSID=` due to imprecise parsing logic.