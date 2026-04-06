# 42 Webserv Fix Report

This file lists exactly what was changed, with what, and why.

## 1) Invalid HTTP request must return 400 (not 501 for bad syntax)

- File: `src/http/HttpRequest.cpp`
- Changed functions:
  - Added: `_isMethodTokenChar(char)`
  - Added: `_isValidMethodToken(const std::string&)`
  - Updated: `HttpRequest::_handleRequestLine(const std::string&)`
- What changed:
  - Added strict method-token validation before method support check.
  - Invalid method syntax (non-token characters) now sets `400 Bad Request`.
  - Only syntactically valid but unsupported methods still return `501 Not Implemented`.
- Why:
  - Bad HTTP syntax must be rejected as `400`.
  - `501` is only for valid-but-unimplemented methods.

## 2) CGI failure handling (execve/script crash)

- File: `src/http/HttpResponse.hpp`
- Added declarations:
  - `bool _runCgi(CGI& cgi, bool writeBody);`
  - `void _applyCgiHeaders(const std::map<std::string, std::string>& cgiHeaders);`

- File: `src/http/HttpResponse.cpp`
- Changed/added:
  - Added internal helpers to normalize header keys and parse CGI `Status` header.
  - Added `HttpResponse::_runCgi(...)`.
  - Added `HttpResponse::_applyCgiHeaders(...)`.
  - Updated `handleGet()` CGI path to use `_runCgi(cgi, false)`.
  - Updated `handlePost()` CGI path to use `_runCgi(cgi, true)`.
- What changed:
  - CGI exit code is now checked with `cgi.getExitStatus()`.
  - Non-zero CGI exit now sets `500 Internal Server Error`.
  - Start failure and CGI I/O fatal failures also set `500`.
- Why:
  - If CGI exists but execution fails/crashes, response must be server error (`500`), not success.

## 3) CGI output handling (full read + headers)

- File: `src/http/HttpResponse.cpp`
- Changed functions:
  - `HttpResponse::_runCgi(...)`
  - `HttpResponse::_applyCgiHeaders(...)`
- What changed:
  - CGI pipe is now drained until EOF after process termination.
  - Response now uses parsed CGI headers:
    - Applies `Content-Type` from CGI output.
    - Parses `Status` header if provided.
    - Copies other CGI headers into response.
  - `Content-Length` is set from the final CGI body size.
  - If CGI omits `Content-Type`, fallback remains `text/html`.
- Why:
  - Avoid truncated CGI responses (partial reads).
  - Honor CGI-generated headers instead of forcing static defaults.

## Validation performed

- Build check: `make -j4` (success).
- Runtime spot checks:
  - `GET /cgi-bin/broken.py` -> `HTTP/1.0 500 Internal Server Error`.
  - `GET /cgi-bin/large_output.py` -> full output received (`2001` lines), `Content-Type: text/plain` propagated.
  - Raw invalid method `G@T` -> `HTTP/1.0 400 Bad Request`.
  - `GET /cgi-bin/infinite.py` -> `504 Gateway Timeout` remains correct.

## 4) Test fixture fixes needed by the suite

- File: `tests/www/noindex_dir/.keep`
- What changed:
  - Added the `noindex_dir` directory (with a placeholder file).
- Why:
  - Test `GET /noindex_dir/` expects an existing directory with `autoindex off` and no index file, which must return `403`, not `404`.

- File: `tests/www/subdir/.keep`
- What changed:
  - Added the `subdir` directory (with a placeholder file).
- Why:
  - Test `DELETE /subdir/` expects deleting a directory path to return `403`; without the directory it becomes `404`.

## Full suite status

- Command run: `./tests/run_tests.sh`
- Result after fixes: `33/33 passed` (`Basic 13/13`, `Strict 20/20`).
