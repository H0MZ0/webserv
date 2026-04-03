# 🧠 Your Webserv CGI & Bonus — Full Walkthrough

---

## Part 1: What is CGI?

### The Problem
Your web server is great at serving **static files** — HTML, images, CSS.  
But what if someone visits `/cgi-bin/hello.py` and you need to **run Python code** and return the result?

Your server doesn't speak Python. It only speaks C++.

### The Solution: CGI
**CGI = Common Gateway Interface**

It's a contract:
> "Dear external program, I'll give you the request info as **environment variables** and the request body on **stdin**. You give me back your output on **stdout**."

### Real-life Analogy 🍕
- **Server** = Restaurant front desk (takes the order)
- **CGI script** = Kitchen chef (makes the food)
- **pipe** = The little window between front desk and kitchen
- **Environment variables** = The order ticket with customer requirements
- **stdin** = Ingredients the customer brought (POST body)
- **stdout** = The plate of food coming back

The front desk **never cooks**. It just passes orders and returns food.

---

## Part 2: The Full CGI Flow (Step by Step)

Here's what happens when someone requests `GET /cgi-bin/hello.py`:

```
Browser ──► Server ──► "Is this CGI?" ──► YES
                            │
                ┌───────────┴───────────┐
                │  1. Create two pipes   │
                │  2. fork()             │
                │  3. Child: execve()    │
                │  4. Parent: read pipe  │
                │  5. Parse CGI output   │
                │  6. Build HTTP response│
                └────────────────────────┘
```

### Step-by-step:

1. **Request arrives** → `GET /cgi-bin/hello.py HTTP/1.1`
2. **Server matches location** → finds `/cgi-bin` location block
3. **Checks `cgi_pass`** → sees `.py → /usr/bin/python3`
4. **Checks file extension** → `.py` matches → **this is CGI!**
5. **Creates 2 pipes** (one for input, one for output)
6. **`fork()`** → clones the server process
7. **Child process**:
   - Redirects stdin to input pipe
   - Redirects stdout to output pipe
   - Calls `execve("/usr/bin/python3", ["python3", "hello.py"], env)`
   - Python script runs and prints to stdout
8. **Parent process**:
   - Writes POST body to input pipe (if any)
   - Reads output from output pipe
9. **Parses output** → separates CGI headers from body
10. **Builds HTTP response** → sends it back to the browser

---

## Part 3: Your Code — Line by Line

### 3.1 — The CGI class structure ([CGI.hpp](file:///home/h0mz0/Desktop/webserv/src/cgi/CGI.hpp))

```cpp
class CGI {
private:
    std::map<std::string, std::string> _envVars;    // The "order ticket" (env vars)
    std::string _scriptPath;                         // e.g., "./cgi-bin/hello.py"
    std::string _interpreterPath;                    // e.g., "/usr/bin/python3"
    std::string _body;                               // POST body (the "ingredients")
    int _inputPipe[2];                               // Pipe: server → script (stdin)
    int _outputPipe[2];                              // Pipe: script → server (stdout)
    pid_t _pid;                                      // Child process ID
    int _exitStatus;                                 // Did the script succeed?
    int _timeout;                                    // Kill after N seconds
    std::string _rawOutput;                          // Everything the script printed
    std::map<std::string, std::string> _cgiHeaders;  // Parsed headers from script
    std::string _responseBody;                       // Parsed body from script
    time_t _startTime;                               // When we launched the script
};
```

> **Think of this class as: everything needed to manage ONE kitchen chef doing ONE order.**

---

### 3.2 — Building the Environment ([CGI.cpp:52-103](file:///home/h0mz0/Desktop/webserv/src/cgi/CGI.cpp#L52-L103))

This is where you fill out the "order ticket" for the chef.

```cpp
void CGI::buildEnvironment(const HttpRequest& req, Server& srv, Location& loc) {
```

Key variables set:

| Env Variable | Value | What It Tells the Script |
|---|---|---|
| `REQUEST_METHOD` | `GET` or `POST` | What kind of request |
| `QUERY_STRING` | `name=bob&age=25` | URL parameters (after `?`) |
| `CONTENT_TYPE` | `application/json` | What format is the body |
| `CONTENT_LENGTH` | `42` | How many bytes in the body |
| `SCRIPT_FILENAME` | `/var/www/cgi-bin/hello.py` | Where the script file is |
| `SERVER_PORT` | `8080` | Which port the server runs on |
| `PATH_INFO` | `/cgi-bin/hello.py` | The URL path |

**Lines 58-62 — Splitting the query string:**
```cpp
size_t qPos = uri.find('?');
if (qPos != std::string::npos) {
    path = uri.substr(0, qPos);     // "/cgi-bin/hello.py"
    query = uri.substr(qPos + 1);   // "name=bob"
}
```
> This separates `/cgi-bin/hello.py?name=bob` into the path and the query.

**Lines 100-102 — Forwarding ALL HTTP headers:**
```cpp
for (...it = headers.begin(); it != headers.end(); ++it)
    _envVars[_toHttpEnvKey(it->first)] = it->second;
```
> Every header like `Accept-Language: en` becomes `HTTP_ACCEPT_LANGUAGE=en`.  
> The helper `_toHttpEnvKey` converts dashes to underscores and uppercases everything.

---

### 3.3 — Pipes: The Communication Channels ([CGI.cpp:109-122](file:///home/h0mz0/Desktop/webserv/src/cgi/CGI.cpp#L109-L122))

```cpp
void CGI::_setupPipes() {
    pipe(_inputPipe);    // Creates inputPipe[0] (read end) and inputPipe[1] (write end)
    pipe(_outputPipe);   // Creates outputPipe[0] (read end) and outputPipe[1] (write end)
    fcntl(_outputPipe[0], F_SETFL, O_NONBLOCK);  // Don't block when reading
    fcntl(_inputPipe[1],  F_SETFL, O_NONBLOCK);  // Don't block when writing
}
```

**Pipe diagram:**
```
                    inputPipe                      outputPipe
  Server ──write──► [1]━━━[0] ──read──► Script ──write──► [1]━━━[0] ──read──► Server
           (POST body)                  (runs code)                  (script output)
```

> **Analogy**: Think of a pipe as a one-way tube. You put things in one end, they come out the other.
> - `inputPipe`: Server pushes POST body → Script reads it as stdin
> - `outputPipe`: Script writes its output → Server reads it

---

### 3.4 — fork() + execve(): Creating the Chef ([CGI.cpp:144-173](file:///home/h0mz0/Desktop/webserv/src/cgi/CGI.cpp#L144-L173))

This is the **core** of CGI. Two steps: clone yourself, then become the script.

#### The Child Process (the chef):
```cpp
void CGI::_executeChild() {
    dup2(_inputPipe[0], STDIN_FILENO);    // "My stdin is now the pipe"
    dup2(_outputPipe[1], STDOUT_FILENO);  // "My stdout is now the pipe"
    _closePipes();                         // Close original pipe FDs (already duped)

    for (int fd = 3; fd < 1024; fd++) close(fd);  // Clean up leaked FDs

    char** env = _envToArray();           // Convert map to char** for execve
    char* const args[] = {
        const_cast<char*>(_interpreterPath.c_str()),  // "/usr/bin/python3"
        const_cast<char*>(_scriptPath.c_str()),       // "./cgi-bin/hello.py"
        NULL
    };
    execve(_interpreterPath.c_str(), args, env);  // BECOME python3
    // If we reach here, execve failed
    _exit(1);
}
```

> **What `dup2` does**: It says "from now on, when I read from stdin, I'm actually reading from the pipe."
> 
> **What `execve` does**: It completely **replaces** the child process with Python. The child process is no longer your C++ code — it IS Python now.
>
> **What `fork` does**: Creates an exact copy of the current process. Returns 0 in the child, and the child's PID in the parent.

#### The Parent Process (the front desk):
```cpp
bool CGI::startCGI() {
    _setupPipes();
    _pid = fork();
    if (_pid == 0) _executeChild();  // Child goes to kitchen
    
    // Parent: close the ends it doesn't need
    close(_inputPipe[0]);   // Parent doesn't read from input pipe
    close(_outputPipe[1]);  // Parent doesn't write to output pipe
    return true;
}
```

**Why close certain pipe ends?**
```
After fork, parent keeps:
  - inputPipe[1]  → to WRITE the POST body TO the script
  - outputPipe[0] → to READ the output FROM the script

After fork, child keeps (via dup2):
  - inputPipe[0]  → becomes STDIN  (reads POST body)
  - outputPipe[1] → becomes STDOUT (writes output)
```

---

### 3.5 — I/O: Feeding the Chef & Getting the Food ([CGI.cpp:180-216](file:///home/h0mz0/Desktop/webserv/src/cgi/CGI.cpp#L180-L216))

#### Writing POST body to the script:
```cpp
ssize_t CGI::writeBodyChunk() {
    if (_body.empty()) {
        close(_inputPipe[1]);  // "I'm done sending input" — script sees EOF on stdin
        return 0;
    }
    ssize_t bytes = write(_inputPipe[1], _body.c_str(), _body.size());
    if (bytes > 0)
        _body.erase(0, bytes);  // Remove what we already sent
    // ...
}
```
> The body is sent in **chunks**. Each call writes some bytes and removes them from `_body`. When empty, close the pipe so the script knows "no more data coming."

#### Reading output from the script:
```cpp
ssize_t CGI::readOutputChunk() {
    char buffer[4096];
    ssize_t bytes = read(_outputPipe[0], buffer, sizeof(buffer));
    if (bytes > 0) _rawOutput.append(buffer, bytes);  // Accumulate output
    else if (bytes == 0) {    // EOF — script finished writing
        close(_outputPipe[0]);
    }
    return bytes;
}
```
> Reads 4KB at a time into a buffer, appends to `_rawOutput`.

---

### 3.6 — Parsing CGI Output ([CGI.cpp:246-270](file:///home/h0mz0/Desktop/webserv/src/cgi/CGI.cpp#L246-L270))

A CGI script outputs something like:
```
Content-Type: text/html\r\n
\r\n
<html><body>Hello!</body></html>
```

The blank line (`\r\n\r\n`) separates **headers** from **body**.

```cpp
void CGI::parseOutput() {
    size_t sep = _rawOutput.find("\r\n\r\n");       // Find the blank line
    if (sep == std::string::npos)
        sep = _rawOutput.find("\n\n");               // Some scripts use just \n\n

    std::string headerBlock = _rawOutput.substr(0, sep);
    _responseBody = _rawOutput.substr(sep + skip);   // Everything after blank line

    // Parse each header line: "Content-Type: text/html" → key="Content-Type", val="text/html"
    while (std::getline(stream, line)) {
        size_t colon = line.find(": ");
        _cgiHeaders[line.substr(0, colon)] = line.substr(colon + 2);
    }
}
```

---

### 3.7 — How CGI is Triggered: The Entry Points

#### In [handleGet()](file:///home/h0mz0/Desktop/webserv/src/http/HttpResponse.cpp#L284-L316):
```cpp
if (_location != NULL && !_location->getcgipass().empty()) {
    if (_isCgiFile(fullPath)) {
        CGI cgi;
        cgi.setScriptPath(fullPath);
        std::string ext = fullPath.substr(fullPath.find_last_of("."));  // ".py"
        cgi.setInterpreter(_location->getcgipass()[ext]);                // "/usr/bin/python3"
        cgi.buildEnvironment(_request, _server, *_location);
        
        if (cgi.startCGI()) {
            while (!cgi.isDone()) {
                cgi.readOutputChunk();
            }
            cgi.parseOutput();
            _body = cgi.getOutput();
        }
    }
}
```

**Decision flow:**
1. Does this location have `cgi_pass` configured? → check
2. Does the file end with a CGI extension (`.py`, `.php`)? → check
3. YES → create CGI object, configure it, run, read output

#### In [handlePost()](file:///home/h0mz0/Desktop/webserv/src/http/HttpResponse.cpp#L366-L391):
Same logic, but **also writes the POST body** to the script:
```cpp
cgi.setRequestBody(_request.getBody());  // Give the "ingredients" to the chef
// ...
while (!cgi.isDone()) {
    cgi.writeBodyChunk();   // ← This is the extra step for POST
    cgi.readOutputChunk();
}
```

---

## Part 4: The Bonus — Multiple CGI Types

### What it means
Instead of supporting only `.py` scripts, your server can handle **any number** of script types — `.py`, `.php`, `.sh`, `.rb`, etc.

### How YOUR code does it

#### In the config file ([bigTest.conf](file:///home/h0mz0/Desktop/webserv/config_files/bigTest.conf#L53)):
```nginx
location /cgi-bin {
    cgi_pass .py /usr/bin/python3;
}
```

You could add more:
```nginx
location /cgi-bin {
    cgi_pass .py  /usr/bin/python3;
    cgi_pass .php /usr/bin/php-cgi;
    cgi_pass .sh  /bin/bash;
}
```

#### The storage — a map, not a string ([Location.hpp:13](file:///home/h0mz0/Desktop/webserv/src/config/Location.hpp#L13)):
```cpp
std::map<std::string, std::string> cgiPass;
//        ↑ extension               ↑ interpreter path
//       ".py"                    "/usr/bin/python3"
//       ".php"                   "/usr/bin/php-cgi"
```

> **This is the key to the bonus**: using a **map** instead of a single string lets you store multiple extension→interpreter pairs.

#### The parser ([Location.cpp:139-152](file:///home/h0mz0/Desktop/webserv/src/config/Location.cpp#L139-L152)):
```cpp
void Location::parsCgiPass(std::vector<std::string> &token, size_t &i) {
    i++;  // skip "cgi_pass"
    // token[i] is now the extension, e.g., ".py"
    // token[i+1] is the interpreter, e.g., "/usr/bin/python3"
    
    cgiPass[token[i - 1]] = token[i];  // Store: ".py" → "/usr/bin/python3"
    i++;
    // expect ";"
}
```

> Each `cgi_pass` line **adds** to the map. Multiple lines = multiple entries.

#### The lookup at execution time ([HttpResponse.cpp:300-301](file:///home/h0mz0/Desktop/webserv/src/http/HttpResponse.cpp#L300-L301)):
```cpp
std::string ext = fullPath.substr(fullPath.find_last_of("."));  // ".py"
cgi.setInterpreter(_location->getcgipass()[ext]);                 // Find matching interpreter
```

> It extracts the extension from the file path and looks it up in the map.

#### The detection ([HttpResponse.cpp:275-282](file:///home/h0mz0/Desktop/webserv/src/http/HttpResponse.cpp#L275-L282)):
```cpp
bool HttpResponse::_isCgiFile(const std::string& path) {
    std::string ext = path.substr(pos);
    return (ext == ".py" || ext == ".sh" || ext == ".php" || ext == ".cgi");
}
```

> ⚠️ **Note**: This function hardcodes the extensions. Ideally, it should check against `_location->getcgipass()` keys instead of hardcoding. This is a potential improvement point.

---

## Part 5: Mental Model 🧠

### The Restaurant Analogy (Complete Version)

```
🏢 YOUR WEB SERVER = A RESTAURANT
━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━

📋 Config file = The restaurant's menu board
   - Lists which kitchens exist (locations)
   - Lists which chefs work in each kitchen (.py → python3, .php → php-cgi)

👤 Client request = A customer walks in with an order

🧑‍💼 Server = The front desk manager
   - Takes the order
   - Looks at the menu board: "Is this a CGI dish?"
   - If YES → passes order to the kitchen

📝 Environment variables = The order ticket
   - Written by the manager
   - Contains: what the customer wants (method), special requests (query string),
     dietary info (content-type), etc.

🔧 Pipes = The two windows between front desk & kitchen
   - Window 1 (inputPipe): Manager slides ingredients IN (POST body)
   - Window 2 (outputPipe): Chef slides the finished plate OUT (response)

🍳 fork() = Hiring a chef (creating a new worker)
🔄 execve() = The chef puts on their uniform (becomes Python/PHP)
📦 Script output = The finished plate:
   - First: a label (CGI headers like "Content-Type: text/html")
   - Then: a blank gap
   - Then: the food (the HTML body)

🪟 close(pipe) = "I'm done, close my window"
⏰ timeout = "If the chef takes too long, fire them" (SIGKILL)
```

---

## Part 6: Debug Mindset 🔍

### When CGI Fails, Check These in Order:

#### 1. 🔍 Does the script exist?
```bash
ls -la ./cgi-bin/hello.py
```
- If not found → you'll get 404 before CGI even starts

#### 2. 🔐 Is the script executable / readable?
```bash
chmod +x ./cgi-bin/hello.py
```
- The **interpreter** needs to be able to read it

#### 3. 🐍 Does the interpreter exist?
```bash
which python3
# /usr/bin/python3
```
- If the path in `cgi_pass` is wrong → `execve` fails → child calls `_exit(1)`

#### 4. 📝 Does the script produce valid CGI output?
Test it manually:
```bash
echo "" | QUERY_STRING="name=bob" REQUEST_METHOD=GET /usr/bin/python3 ./cgi-bin/hello.py
```
Expected output format:
```
Content-Type: text/html

<html>Hello bob!</html>
```
- Must have headers, **blank line**, then body
- If missing blank line → `parseOutput()` puts everything in body, no headers parsed

#### 5. 🗺️ Is the config correct?
```nginx
cgi_pass .py /usr/bin/python3;   ✅  extension + interpreter + semicolon
cgi_pass /usr/bin/python3;       ❌  missing extension
cgi_pass .py;                     ❌  missing interpreter
```

#### 6. 🔌 Pipe problems?
- If the parent doesn't close `_inputPipe[1]`, the script **hangs forever** waiting for more stdin
- If the parent doesn't close unused pipe ends → file descriptor leak

#### 7. ⏰ Timeout?
- Default is 30 seconds. If the script hangs, `checkTimeout()` kills it
- Check: is the script stuck in an infinite loop?

### Common Bugs Table:

| Symptom | Likely Cause |
|---|---|
| Empty response body | Script doesn't print `\n\n` separator |
| 500 error | `execve` failed (wrong interpreter path) |
| Server hangs | Didn't close write-end of inputPipe → script waits for EOF |
| Garbled output | Script outputs binary or wrong encoding |
| "Permission denied" | Script or interpreter not executable |
| Works for `.py` not `.php` | Missing `cgi_pass .php /usr/bin/php-cgi;` in config |
| CGI detected for wrong files | `_isCgiFile()` hardcodes extensions instead of reading from config |

---

## Part 7: Quick Check — Do You Understand? 🤔

Before the exercises, answer these mentally:
- **Q1**: Why do we need TWO pipes, not one?
- **Q2**: After `fork()`, what happens if `execve()` fails?
- **Q3**: Why do we close `_inputPipe[0]` in the parent?

<details>
<summary>Answers</summary>

- **A1**: Pipes are one-directional. One sends data TO the script (POST body), one receives data FROM the script (output). You can't do both on one pipe.
- **A2**: The code after `execve` runs — which is `_freeEnvArray(env); _exit(1);`. The child exits with status 1, and the parent sees `_exitStatus = 1` via `waitpid`.
- **A3**: The parent doesn't need to READ from the input pipe — only the child reads from it (as its stdin). Keeping unused ends open wastes file descriptors and can cause hangs.

</details>

---

## Part 8: Exercises 📝

### Exercise 1: Trace the Flow
Given this config:
```nginx
location /scripts {
    cgi_pass .py /usr/bin/python3;
    cgi_pass .sh /bin/bash;
}
```
And this request: `POST /scripts/upload.py HTTP/1.1` with body `name=ali`

**Write down, in order:**
1. Which function detects this is CGI?
2. What is the value of `_interpreterPath`?
3. What is the value of `CONTENT_LENGTH` env var?
4. Which pipe carries the string `name=ali`?
5. Which pipe carries the HTML response?

---

### Exercise 2: Find the Bug
Look at `_isCgiFile()` in [HttpResponse.cpp:275-282](file:///home/h0mz0/Desktop/webserv/src/http/HttpResponse.cpp#L275-L282):

```cpp
bool HttpResponse::_isCgiFile(const std::string& path) {
    std::string ext = path.substr(pos);
    return (ext == ".py" || ext == ".sh" || ext == ".php" || ext == ".cgi");
}
```

**Question**: If you add `cgi_pass .rb /usr/bin/ruby;` to the config, will `.rb` scripts work? Why or why not? How would you fix it?

---

### Exercise 3: What Happens if...?
Scenario: A Python CGI script outputs this (note: **no blank line** between header and body):

```
Content-Type: text/html
<html>Hello World</html>
```

1. What will `parseOutput()` do?
2. What will `getOutput()` return?
3. What will `getHeaders()` return?
4. Will the browser display "Hello World" correctly?

---

> 💬 **Try answering the exercises, then tell me your answers — I'll correct and explain anything you got wrong!**
