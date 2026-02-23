# Plan: Complete CGI + Bonus Implementation Guide

You're implementing CGI execution and all bonus features (AutoIndex, Sessions, Multi-CGI, Custom Errors, Redirects, Enhanced Uploads). This guide provides prototypes, implementation strategies, and technical explanations. Your teammates build the core HTTP server; you build on top of their foundation.

---

## **PART 1: CGI IMPLEMENTATION (MANDATORY)**

### **Step 1.1: CGI Class Header ([include/CGI.hpp](include/CGI.hpp))**

**What you need:**
```cpp
class CGI {
private:
    std::map<std::string, std::string> _envVars;      // CGI environment variables
    std::string _scriptPath;                           // Full path to CGI script
    std::string _interpreterPath;                      // Path to interpreter (/usr/bin/python3)
    std::string _body;                                 // POST data to send to CGI
    int _inputPipe[2];                                 // Pipe for stdin
    int _outputPipe[2];                                // Pipe for stdout  
    int _errorPipe[2];                                 // Pipe for stderr
    pid_t _pid;                                        // Child process ID
    int _exitStatus;                                   // CGI script exit code
    int _timeout;                                      // Timeout in seconds (default 30)
    std::string _rawOutput;                            // Full CGI output (headers + body)
    
public:
    // Orthodox Canonical Form (C++98 requirement)
    CGI();
    CGI(const CGI& other);
    CGI& operator=(const CGI& other);
    ~CGI();
    
    // Configuration
    void setScriptPath(const std::string& path);
    void setInterpreter(const std::string& interpreter);
    void setRequestBody(const std::string& body);
    void setTimeout(int seconds);
    
    // Environment building (from Request object)
    void buildEnvironment(const Request& req, const Server& srv, const Location& loc);
    void addEnvVar(const std::string& key, const std::string& value);
    
    // Execution
    bool execute();                                     // Main execution function
    
    // Output retrieval
    std::string getOutput() const;                      // Parsed body only
    std::string getRawOutput() const;                   // Full output with headers
    std::map<std::string, std::string> getHeaders();    // Parsed CGI headers
    int getExitStatus() const;
    
private:
    // Internal helpers
    void _setupPipes();                                 // Create pipes
    void _closePipes();                                 // Close all pipes
    void _executeChild();                               // Child process logic
    void _executeParent();                              // Parent process logic
    char** _envToArray();                               // Convert map to char** for execve
    void _freeEnvArray(char** env);                     // Free allocated memory
    std::string _readFromPipe(int fd, int timeoutSec);  // Non-blocking read with timeout
    void _parseOutput();                                // Separate headers from body
};
```

**Why this design:**
- **Environment map**: CGI/1.1 requires ~20 meta-variables, map is clean storage
- **Three pipes**: stdin (send POST data), stdout (get response), stderr (log errors)
- **PID tracking**: Need to wait on child, kill on timeout, prevent zombies
- **Raw output storage**: CGI sends headers then body, need to parse them
- **Timeout**: Prevent infinite-running scripts from blocking server

---

### **Step 1.2: Environment Variable Builder**

**Function:** `void buildEnvironment(const Request& req, const Server& srv, const Location& loc)`

**How to implement:**
1. Extract data from Request object (method, URI, headers, query string)
2. Build each CGI meta-variable according to RFC 3875
3. Add to `_envVars` map

**Required variables (WHY each is needed):**

```cpp
// MANDATORY variables:
GATEWAY_INTERFACE = "CGI/1.1"           // CGI version (spec requirement)
REQUEST_METHOD = "GET" or "POST"         // How client made request
SCRIPT_NAME = "/cgi-bin/script.py"       // Virtual path to script
QUERY_STRING = "name=value&id=123"       // Everything after ? in URL
SERVER_NAME = "localhost"                // Server hostname
SERVER_PORT = "8080"                     // Server port
SERVER_PROTOCOL = "HTTP/1.1"             // HTTP version
CONTENT_TYPE = "application/x-www-form-urlencoded"  // POST body type
CONTENT_LENGTH = "42"                    // POST body size in bytes

// PATH_INFO handling (complex but important):
// If URL is /cgi-bin/script.py/extra/path/info
// SCRIPT_NAME = /cgi-bin/script.py
// PATH_INFO = /extra/path/info
// PATH_TRANSLATED = /full/filesystem/path/extra/path/info

// HTTP headers -> CGI variables:
// All HTTP headers become HTTP_* variables
// "Content-Type: text/html" -> already in CONTENT_TYPE
// "User-Agent: Mozilla" -> HTTP_USER_AGENT="Mozilla"
// "Cookie: session=abc" -> HTTP_COOKIE="session=abc"
// Convert header names: lowercase -> uppercase, dash -> underscore

// Network info:
REMOTE_ADDR = "127.0.0.1"                // Client IP
REMOTE_HOST = "localhost"                // Client hostname (optional, can equal REMOTE_ADDR)
SERVER_SOFTWARE = "webserv/1.0"          // Your server name
```

**Algorithm for PATH_INFO:**
```
1. Parse request URI: /cgi-bin/test.py/extra/path?query=1
2. Find script location: /cgi-bin/ (from Location config)
3. Extract script name: test.py
4. Everything between script and ? is PATH_INFO: /extra/path
5. Translate PATH_INFO to filesystem path using document root
```

**Why PATH_INFO matters:** Allows RESTful URLs like `/api.cgi/users/123`

---

### **Step 1.3: Process Execution**

**Function:** `bool execute()`

**Algorithm (step-by-step):**

```
1. SETUP PHASE:
   - Create 3 pipes: _inputPipe, _outputPipe, _errorPipe
   - Each pipe() creates 2 fds: [0] = read, [1] = write
   - Set non-blocking mode on parent pipes: fcntl(fd, F_SETFL, O_NONBLOCK)
   
2. FORK:
   - pid = fork()
   - Returns 0 in child, child PID in parent, -1 on error
   
3. CHILD PROCESS (if pid == 0):
   - Close parent-side pipe ends
   - Redirect pipes to standard streams:
     * dup2(_inputPipe[0], STDIN_FILENO)   // stdin reads from pipe
     * dup2(_outputPipe[1], STDOUT_FILENO) // stdout writes to pipe
     * dup2(_errorPipe[1], STDERR_FILENO)  // stderr writes to pipe
   - Close original pipe fds (already duplicated)
   - Convert _envVars map to char** array
   - Build argv: {interpreter_path, script_path, NULL}
   - execve(interpreter_path, argv, env_array)
   - If execve returns, it failed -> exit(1)
   
4. PARENT PROCESS (if pid > 0):
   - Close child-side pipe ends
   - Write request body to _inputPipe[1] (for POST requests)
   - Close write end when done (signals EOF to child)
   - Read from _outputPipe[0] with timeout
   - Read from _errorPipe[0] (log any errors)
   - Wait for child: waitpid(pid, &status, WNOHANG) in loop
   - If timeout exceeded, kill(pid, SIGKILL) and clean up
   - Store exit status
   
5. CLEANUP:
   - Close all remaining pipe fds
   - Free allocated memory (env array)
   - Parse output to separate headers from body
```

**Why this approach:**
- **fork()**: Unix way to create new process, isolates CGI from server
- **dup2()**: Redirects stdout/stdin so CGI script reads/writes through pipes
- **execve()**: Replaces child process with CGI interpreter, doesn't return on success
- **Non-blocking pipes**: Server must handle multiple clients, can't block forever
- **WNOHANG**: Check if child finished without blocking parent

---

### **Step 1.4: Reading Output with Timeout**

**Function:** `std::string _readFromPipe(int fd, int timeoutSec)`

**Algorithm:**
```
1. Create buffer (char buffer[8192])
2. Record start time (time_t start = time(NULL))
3. Loop until timeout:
   - Calculate time remaining
   - Use select() or poll() with timeout on fd
   - If fd ready to read:
     * read() into buffer
     * Append to result string
     * If read returns 0, pipe closed (end of output)
   - If timeout exceeded, break
4. Return accumulated output
```

**Why select/poll:**
- Allows timeout while waiting for data
- Prevents infinite blocking on misbehaving CGI
- Can monitor multiple fds simultaneously (stdout + stderr)

**Alternative using alarm():**
```
1. Set up SIGALRM handler
2. alarm(timeoutSec) before read loop
3. If SIGALRM fires, interrupt read and kill child
4. alarm(0) to cancel if finished early
```

---

### **Step 1.5: Output Parsing**

**Function:** `void _parseOutput()`

**CGI output format:**
```
Content-Type: text/html\r\n
Set-Cookie: session=abc\r\n
Status: 200 OK\r\n
\r\n
<html><body>Hello</body></html>
```

**Algorithm:**
```
1. Find first "\r\n\r\n" or "\n\n" (header/body separator)
2. Split _rawOutput at separator
3. Parse header section line by line:
   - Split on first ':'
   - Store in headers map
4. Body is everything after separator
5. Special handling for Status header (becomes HTTP status line)
```

**Why parse headers:**
- CGI can set custom headers (cookies, redirects)
- Status header determines HTTP response code
- Content-Type tells browser how to interpret body

---

### **Step 1.6: Integration with Router**

**In [logic/Router.cpp](logic/Router.cpp):**

**Function:** `Response handleRequest(const Request& req)`

**Algorithm:**
```
1. Match request path to Location blocks
2. Check if path matches CGI pattern:
   - Extension in CGI extensions (.py, .php, .pl)
   - OR path starts with CGI location (/cgi-bin/)
3. If CGI:
   - Create CGI object
   - Set script path, interpreter, body
   - buildEnvironment(req, srv, loc)
   - execute()
   - If exit status != 0, return 500 error
   - Parse CGI output headers
   - Build Response from CGI output
4. Else: handle as static file or other handler
```

---

## **PART 2: MULTI-INTERPRETER SUPPORT (BONUS)**

### **Step 2.1: Interpreter Detection**

**Function:** `std::string getInterpreter(const std::string& scriptPath, const Location& loc)`

**Algorithm:**
```
1. Extract extension from scriptPath (.py, .php, .pl, .sh, .cgi)
2. Check Location config for interpreter mapping:
   - loc.getCgiPath(".py") -> "/usr/bin/python3"
3. If not in config, use default mappings:
   - .py -> /usr/bin/python3
   - .php -> /usr/bin/php-cgi (NOT php CLI!)
   - .pl -> /usr/bin/perl
   - .sh -> /bin/bash
   - .cgi -> check shebang
4. If .cgi or no extension:
   - Open script file
   - Read first line
   - If starts with #!, extract interpreter path
   - Else, make script executable and execute directly
5. Validate interpreter exists: access(path, X_OK)
```

**Why php-cgi not php:**
- `php` is CLI version, doesn't parse CGI headers correctly
- `php-cgi` implements CGI protocol properly

**Why shebang parsing:**
- Allows `.cgi` scripts to specify their own interpreter
- Mimics how Unix shell executes scripts

---

### **Step 2.2: Configuration Parsing**

**In [core/Config.cpp](core/Config.cpp), add to Location class:**

```cpp
class Location {
private:
    std::map<std::string, std::string> _cgiInterpreters;  // ext -> interpreter path
    
public:
    void setCgiPath(const std::string& ext, const std::string& path);
    std::string getCgiPath(const std::string& ext) const;
};
```

**Config file syntax:**
```nginx
location /cgi-bin/ {
    cgi_path .py /usr/bin/python3;
    cgi_path .php /usr/bin/php-cgi;
    cgi_path .pl /usr/bin/perl;
    cgi_timeout 30;
}
```

**Parser algorithm:**
```
1. Tokenize config line
2. If token == "cgi_path":
   - Next token is extension
   - Next token is path
   - Call location.setCgiPath(ext, path)
```

---

## **PART 3: AUTOINDEX (BONUS)**

### **Step 3.1: AutoIndex Class**

**In [logic/AutoIndex.cpp](logic/AutoIndex.cpp):**

```cpp
class AutoIndex {
private:
    std::string _dirPath;         // Filesystem directory path
    std::string _requestPath;     // URL path
    
public:
    AutoIndex(const std::string& dirPath, const std::string& requestPath);
    std::string generateHTML();   // Returns HTML listing
    
private:
    struct FileInfo {
        std::string name;
        bool isDirectory;
        off_t size;               // File size in bytes
        time_t modTime;           // Last modified timestamp
    };
    
    std::vector<FileInfo> _getDirectoryEntries();
    std::string _formatSize(off_t bytes);          // 1024 -> "1.0K"
    std::string _formatTime(time_t t);             // Unix time -> "2026-02-14 15:30"
    static bool _compareEntries(const FileInfo& a, const FileInfo& b);
};
```

**Function:** `std::string generateHTML()`

**Algorithm:**
```
1. Call _getDirectoryEntries() to get all files/dirs
2. Sort entries: directories first, then alphabetically
3. Build HTML string:
   - Start with header: <h1>Index of /path/</h1>
   - Create table with columns: Name, Size, Modified
   - For each entry:
     * If directory: append / to name, link to name/
     * If file: show size, link to name
     * Format modification time
4. Add parent directory link (..) if not root
5. Wrap in minimal HTML template with CSS
6. Return complete HTML string
```

**Function:** `std::vector<FileInfo> _getDirectoryEntries()`

**Algorithm:**
```
1. DIR* dir = opendir(_dirPath.c_str())
2. Check if NULL (permission denied, not a directory)
3. Loop: struct dirent* entry = readdir(dir)
4. For each entry:
   - Skip "." (current dir)
   - Include ".." (parent dir)
   - Build full path: _dirPath + "/" + entry->d_name
   - Call stat() to get file info
   - Create FileInfo struct with name, isDir, size, modTime
   - Add to vector
5. closedir(dir)
6. Return vector
```

**Why stat():**
- `readdir()` only gives name and type
- `stat()` gives size, timestamps, permissions
- Need size for display, type to determine if directory

---

### **Step 3.2: Integration with Router**

**In [logic/Router.cpp](logic/Router.cpp), modify static file handler:**

```cpp
if (path is directory) {
    if (index file exists) {
        serve index file
    } else if (location.autoIndexEnabled()) {
        AutoIndex ai(filesystem_path, request_path);
        std::string html = ai.generateHTML();
        return Response(200, html, "text/html");
    } else {
        return Response(403, "Forbidden");
    }
}
```

---

## **PART 4: SESSION MANAGEMENT (BONUS)**

### **Step 4.1: Session Class**

**In [logic/Session.cpp](logic/Session.cpp):**

```cpp
class SessionManager {
private:
    struct SessionData {
        std::map<std::string, std::string> data;  // Key-value storage
        time_t lastAccess;                        // For expiration
    };
    
    static std::map<std::string, SessionData> _sessions;  // sessionID -> data
    static int _timeout;                                   // Seconds until expiration
    
public:
    static std::string createSession();
    static bool sessionExists(const std::string& id);
    static void set(const std::string& sessionId, const std::string& key, const std::string& value);
    static std::string get(const std::string& sessionId, const std::string& key);
    static void destroy(const std::string& sessionId);
    static void cleanExpired();  // Remove old sessions
    
private:
    static std::string _generateId();  // UUID or hash-based ID
};
```

**Function:** `std::string _generateId()`

**Algorithm:**
```
1. Create unique string from:
   - Current timestamp: time(NULL)
   - Process ID: getpid()
   - Random number: rand()
   - Counter (static variable)
2. Concatenate components
3. Hash with simple algorithm (you can use MD5-like approach):
   - XOR bytes, rotate bits
   - Or just use hex representation of combined values
4. Return 32-character hex string
```

**Function:** `void cleanExpired()`

**Algorithm:**
```
1. time_t now = time(NULL)
2. Iterate through _sessions map
3. If (now - session.lastAccess) > _timeout:
   - Erase session from map
4. Call this periodically (every request or timer-based)
```

---

### **Step 4.2: Cookie Handling**

**In Request class, add:**
```cpp
std::string getCookie(const std::string& name) const;  // Parse Cookie header
```

**In Response class, add:**
```cpp
void setCookie(const std::string& name, const std::string& value, int maxAge);
```

**Algorithm for parsing Cookie header:**
```
Input: "Cookie: session_id=abc123; user=john"

1. Get Cookie header from request
2. Split by ';' to get individual cookies
3. For each cookie:
   - Trim whitespace
   - Split on '=' to get name and value
   - If name matches requested name, return value
4. Return empty string if not found
```

**Algorithm for setting cookie:**
```
1. Build Set-Cookie header:
   "Set-Cookie: name=value; Max-Age=3600; Path=/; HttpOnly"
2. Add to response headers
```

**Why HttpOnly:**
- Prevents JavaScript from accessing cookie
- Security best practice for session cookies

---

## **PART 5: ENHANCED UPLOAD (BONUS)**

### **Step 5.1: Multipart Parser**

**In [logic/Upload.cpp](logic/Upload.cpp):**

```cpp
class Upload {
private:
    std::string _boundary;
    std::string _uploadDir;
    
public:
    Upload(const std::string& contentType, const std::string& uploadDir);
    std::vector<UploadedFile> parseMultipart(const std::string& body);
    
private:
    struct UploadedFile {
        std::string fieldName;      // Form field name
        std::string filename;        // Original filename
        std::string contentType;
        std::string data;           // File content
    };
    
    std::string _extractBoundary(const std::string& contentType);
    std::string _extractFilename(const std::string& disposition);
    std::string _generateSafeFilename(const std::string& original);
};
```

**Multipart format:**
```
------WebKitFormBoundary7MA4YWxkTrZu0gW
Content-Disposition: form-data; name="file"; filename="test.txt"
Content-Type: text/plain

File content here
------WebKitFormBoundary7MA4YWxkTrZu0gW--
```

**Algorithm for parseMultipart:**
```
1. Extract boundary from Content-Type header
2. Split body by boundary string
3. For each part:
   - Split on \r\n\r\n (headers from content)
   - Parse Content-Disposition header:
     * Extract name="..." 
     * Extract filename="..." (if file upload)
   - Store content
4. For each file part:
   - Generate safe filename (sanitize, add UUID if collision)
   - Write to upload directory
   - Return file info (path, original name)
```

**Why sanitize filename:**
- User could upload "../../../etc/passwd"
- Remove path separators, keep only basename
- Prevent directory traversal attacks

---

## **PART 6: CUSTOM ERROR PAGES (BONUS)**

### **Step 6.1: Error Page Handler**

**In [http/ErrorResponse.cpp](http/ErrorResponse.cpp):**

```cpp
class ErrorResponse {
public:
    static Response generate(int statusCode, const Server& srv);
    
private:
    static std::string _loadCustomPage(int statusCode, const Server& srv);
    static std::string _generateDefaultPage(int statusCode);
    static std::string _getStatusMessage(int statusCode);
};
```

**Function:** `Response generate(int statusCode, const Server& srv)`

**Algorithm:**
```
1. Check server config for error_page directive:
   - srv.getErrorPage(404) -> "/custom404.html"
2. If custom page path exists:
   - Build full filesystem path
   - Try to read file
   - If successful, return content with original status code
3. If custom page missing or error reading:
   - Fall back to _generateDefaultPage()
4. Build Response object with correct status, headers, body
```

**Function:** `std::string _generateDefaultPage(int statusCode)`

**Algorithm:**
```
1. Build simple HTML:
   <!DOCTYPE html>
   <html><head><title>404 Not Found</title></head>
   <body>
   <h1>404 Not Found</h1>
   <p>The requested resource was not found.</p>
   <hr><p>webserv/1.0</p>
   </body></html>
2. Replace status code and message dynamically
3. Return HTML string
```

---

## **PART 7: REDIRECTIONS (BONUS)**

### **Step 7.1: Redirect Handler**

**In [logic/Router.cpp](logic/Router.cpp), add to Location class:**

```cpp
class Location {
private:
    int _redirectCode;        // 301, 302, 307, etc.
    std::string _redirectUrl;
    
public:
    bool hasRedirect() const;
    int getRedirectCode() const;
    std::string getRedirectUrl() const;
};
```

**Function:** `Response handleRedirect(const Location& loc)`

**Algorithm:**
```
1. Get redirect code and URL from location
2. Build minimal Response:
   - Status line: HTTP/1.1 301 Moved Permanently
   - Location header: Location: /new-url
   - Empty body (or minimal HTML with link)
3. Return Response
```

**Config syntax:**
```nginx
location /old-path {
    return 301 /new-path;
}
```

**Redirect codes:**
- **301**: Permanent redirect (browsers cache it)
- **302**: Temporary redirect (don't cache)
- **307**: Temporary, preserve method (POST stays POST)
- **308**: Permanent, preserve method

---

## **IMPLEMENTATION ORDER & DEPENDENCIES**

```
Week 1: Core CGI (depends on Request/Response from teammates)
├─ CGI class skeleton
├─ Environment variable builder (needs Request interface)
└─ Test with simple GET to hello-world script

Week 2: CGI Process Execution
├─ Pipe setup & fork/exec
├─ Output reading with timeout
├─ Output parsing (separate headers/body)
└─ Router integration

Week 3: Multi-Interpreter + Upload
├─ Interpreter detection & config
├─ Multipart parser
└─ Session manager basics

Week 4: Polish & Remaining Bonuses
├─ AutoIndex
├─ Custom error pages
├─ Redirects
└─ Testing & bug fixes
```

---

## **TESTING STRATEGY**

**CGI Test Scripts:**

```python
#!/usr/bin/env python3
# test_env.py - Print all environment variables
import os
print("Content-Type: text/plain\r\n\r\n")
for key, value in os.environ.items():
    print(f"{key}={value}")
```

```python
#!/usr/bin/env python3
# test_post.py - Echo POST data
import sys
print("Content-Type: text/plain\r\n\r\n")
print(sys.stdin.read())
```

```python
#!/usr/bin/env python3
# test_timeout.py - Sleep for 60 seconds
import time
print("Content-Type: text/plain\r\n\r\n")
time.sleep(60)
print("This should timeout!")
```

**Test Commands:**
```bash
# Simple GET
curl http://localhost:8080/cgi-bin/test_env.py

# GET with query string
curl http://localhost:8080/cgi-bin/test.py?name=value

# POST
curl -X POST -d "key=value" http://localhost:8080/cgi-bin/test_post.py

# Multipart upload
curl -F "file=@test.txt" http://localhost:8080/upload

# Session test
curl -c cookies.txt http://localhost:8080/cgi-bin/session.py
curl -b cookies.txt http://localhost:8080/cgi-bin/session.py

# AutoIndex
curl http://localhost:8080/files/

# Redirect
curl -I http://localhost:8080/old-path
```

**Verify zombie processes:**
```bash
# Before test
ps aux | grep defunct

# Run concurrent CGI requests
siege -c 50 -r 10 http://localhost:8080/cgi-bin/test.py

# After test - should be 0
ps aux | grep defunct
```

---

## **COMMON PITFALLS & HOW TO AVOID**

1. **Zombie processes**
   - WHY: Forgot to waitpid() after fork
   - FIX: Always call waitpid() to reap child

2. **Pipe deadlock**
   - WHY: Parent writes to full pipe buffer while child blocked writing
   - FIX: Non-blocking I/O, close unused pipe ends

3. **CGI headers not parsed**
   - WHY: Looking for \n\n but CGI uses \r\n\r\n
   - FIX: Check for both separators

4. **PHP returns empty**
   - WHY: Using `php` instead of `php-cgi`
   - FIX: Use php-cgi binary

5. **Environment variables missing**
   - WHY: Forgot to convert headers to HTTP_* format
   - FIX: Loop through all request headers, add HTTP_ prefix

6. **Timeout doesn't work**
   - WHY: Blocking read() ignores alarm()
   - FIX: Use select()/poll() with timeout parameter

7. **PATH_INFO wrong**
   - WHY: Including query string in PATH_INFO
   - FIX: Parse URL correctly, ? separates path from query

---

## **SUMMARY**

This guide provides you with:
- Complete class prototypes for all components
- Detailed algorithms for each function
- Explanations of WHY each part is needed
- Common pitfalls and solutions
- Testing strategy
- Implementation timeline

**Your next steps:**
1. Review this entire document
2. Ask questions about any unclear parts
3. Start with Step 1.1: Implement CGI class header
4. Work through each section systematically
5. Test incrementally after each major step

Good luck with your implementation!
