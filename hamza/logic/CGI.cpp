#include "../include/CGI.hpp"
#include "../include/Server.hpp"
#include "../include/Location.hpp"
#include "../include/Request.hpp"
#include <unistd.h>
#include <cstring>
#include <streambuf>
#include <sstream>
#include <csignal>
#include <cerrno>
#include <ctime>
#include <stdexcept>


CGI::CGI() : _pid(-1), _exitStatus(-1), _timeout(30) {
    _inputPipe[0] = _inputPipe[1] = -1;
    _outputPipe[0] = _outputPipe[1] = -1;
    _errorPipe[0] = _errorPipe[1] = -1;
}

CGI::~CGI() {
    _closePipes();
}


// Configuration
void CGI::setScriptPath(const std::string& path) {
    _scriptPath = path;
}

void CGI::setInterpreter(const std::string& interpreter) {
    _interpreterPath = interpreter;
}

void CGI::setRequestBody(const std::string& body) {
    _body = body;
}

void CGI::setTimeout(int seconds) {
    _timeout = seconds;
}



// Environment building (from Request object)
void CGI::buildEnvironment(const Request& req, const Server& srv, const Location& loc) {
    _envVars.clear();

    // ── Mandatory CGI/1.1 meta-variables (RFC 3875) ───────────────────────────
    _envVars["GATEWAY_INTERFACE"] = "CGI/1.1";
    _envVars["SERVER_SOFTWARE"]   = "webserv/1.0";
    _envVars["SERVER_PROTOCOL"]   = req.getHttpVersion().empty() ? "HTTP/1.1" : req.getHttpVersion();
    _envVars["SERVER_NAME"]       = srv.getServerName();
    std::ostringstream portoss;
    portoss << srv.getPort();
    _envVars["SERVER_PORT"]       = portoss.str();

    _envVars["REQUEST_METHOD"]    = req.getMethod();
    _envVars["SCRIPT_NAME"]       = req.getScriptPath();
    _envVars["SCRIPT_FILENAME"]   = loc.getRoot() + req.getScriptPath();
    _envVars["QUERY_STRING"]      = req.getQuery();
    _envVars["REMOTE_ADDR"]       = req.getRemoteAddr();
    _envVars["REMOTE_HOST"]       = req.getRemoteAddr();  // DNS lookup omitted

    // PATH_INFO / PATH_TRANSLATED
    _envVars["PATH_INFO"]         = req.getPathInfo();
    if (!req.getPathInfo().empty())
        _envVars["PATH_TRANSLATED"] = loc.getRoot() + req.getPathInfo();
    else
        _envVars["PATH_TRANSLATED"] = "";

    // REQUEST_URI — full URI including query string (needed by PHP, many scripts)
    std::string reqUri = req.getUri();
    if (!req.getQuery().empty()) reqUri += "?" + req.getQuery();
    _envVars["REQUEST_URI"]       = reqUri;

    // DOCUMENT_ROOT — needed by php-cgi
    _envVars["DOCUMENT_ROOT"]     = loc.getRoot();

    // Content headers (only set when present to avoid empty string side-effects)
    std::string ct = req.getHeader("content-type");
    std::string cl = req.getHeader("content-length");
    _envVars["CONTENT_TYPE"]   = ct;
    _envVars["CONTENT_LENGTH"] = cl.empty() ? "0" : cl;

    // REDIRECT_STATUS — required by php-cgi to accept CGI requests
    _envVars["REDIRECT_STATUS"] = "200";

    // ── HTTP_* variables — forward all request headers ────────────────────────
    // Standard ones first (always set regardless of whether client sent them)
    _envVars["HTTP_HOST"]            = req.getHeader("host");
    _envVars["HTTP_COOKIE"]          = req.getHeader("cookie");
    _envVars["HTTP_ACCEPT"]          = req.getHeader("accept");
    _envVars["HTTP_ACCEPT_LANGUAGE"] = req.getHeader("accept-language");
    _envVars["HTTP_ACCEPT_ENCODING"] = req.getHeader("accept-encoding");
    _envVars["HTTP_USER_AGENT"]      = req.getHeader("user-agent");
    _envVars["HTTP_REFERER"]         = req.getHeader("referer");
    _envVars["HTTP_CONNECTION"]      = req.getHeader("connection");
}


void CGI::addEnvVar(const std::string& key, const std::string& value) {
    _envVars[key] = value;
}

// Main execution function
// Execution
bool CGI::execute() {
    if (_scriptPath.empty() || _interpreterPath.empty())
        throw std::runtime_error("Script path or interpreter not set");
    signal(SIGPIPE, SIG_IGN);
    _setupPipes();
    _pid = fork();
    if (_pid == -1) throw std::runtime_error("fork failed");
    if (_pid == 0)
        _executeChild();
    else
        _executeParent();
    return (_exitStatus == 0);
}

// Output retrieval
std::string CGI::getOutput() const {                      // Parsed body only
    return _responseBody;
}

std::string CGI::getRawOutput() const {                   // Full output with headers
    return _rawOutput;
}

std::map<std::string, std::string> CGI::getHeaders() {    // Parsed CGI headers
    return _cgiHeaders;
}

int CGI::getExitStatus() const {
    return _exitStatus;
}



void CGI::_setupPipes() {
    if (pipe(_inputPipe) == -1)
        throw std::runtime_error("Failed to create input pipe");
    if (pipe(_outputPipe) == -1) {
        close(_inputPipe[0]); close(_inputPipe[1]);
        _inputPipe[0] = _inputPipe[1] = -1;
        throw std::runtime_error("Failed to create output pipe");
    }
    if (pipe(_errorPipe) == -1) {
        close(_inputPipe[0]);  close(_inputPipe[1]);
        close(_outputPipe[0]); close(_outputPipe[1]);
        _inputPipe[0]  = _inputPipe[1]  = -1;
        _outputPipe[0] = _outputPipe[1] = -1;
        throw std::runtime_error("Failed to create error pipe");
    }
    fcntl(_outputPipe[0], F_SETFL, O_NONBLOCK);
    fcntl(_errorPipe[0],  F_SETFL, O_NONBLOCK);
    fcntl(_inputPipe[1],  F_SETFL, O_NONBLOCK);
}

void CGI::_closePipes() {
    if (_inputPipe[0]  != -1) close(_inputPipe[0]);
    if (_inputPipe[1]  != -1) close(_inputPipe[1]);
    if (_outputPipe[0] != -1) close(_outputPipe[0]);
    if (_outputPipe[1] != -1) close(_outputPipe[1]);
    if (_errorPipe[0]  != -1) close(_errorPipe[0]);
    if (_errorPipe[1]  != -1) close(_errorPipe[1]);

}

void CGI::_executeChild() {
    if (dup2(_inputPipe[0], STDIN_FILENO) == -1)   _exit(1);
    close(_inputPipe[0]);
    close(_inputPipe[1]);

    if (dup2(_outputPipe[1], STDOUT_FILENO) == -1) _exit(1);
    close(_outputPipe[0]);
    close(_outputPipe[1]);

    if (dup2(_errorPipe[1], STDERR_FILENO) == -1)  _exit(1);
    close(_errorPipe[0]);
    close(_errorPipe[1]);

    // FIX: close all other inherited FDs (listening sockets, client fds).
    // Without this the child holds them open, preventing proper server shutdown
    // and confusing the OS about which process owns which socket.
    for (int fd = 3; fd < 1024; fd++)
        close(fd);

    char** env = _envToArray();
    char* const args[] = {const_cast<char*>(_interpreterPath.c_str()),
                          const_cast<char*>(_scriptPath.c_str()), NULL};
    execve(_interpreterPath.c_str(), args, env);
    _freeEnvArray(env);
    _exit(1);
}
// Helper: kill child and wait, using SIGTERM then SIGKILL fallback
static void _killAndWait(pid_t pid) {
    kill(pid, SIGTERM);
    usleep(500000);
    if (waitpid(pid, NULL, WNOHANG) == 0)
        kill(pid, SIGKILL);
    waitpid(pid, NULL, 0);
}

void CGI::_executeParent() {
    // Close child-side ends; mark as -1 so destructor doesn't double-close
    close(_inputPipe[0]);  _inputPipe[0]  = -1;
    close(_outputPipe[1]); _outputPipe[1] = -1;
    close(_errorPipe[1]);  _errorPipe[1]  = -1;

    std::string output;
    std::string errorOutput;
    char buf[4096];
    size_t bytesWritten = 0;
    size_t totalBytes   = _body.size();
    time_t startTime    = time(NULL);

    // Interleaved select loop: write stdin + read stdout/stderr simultaneously
    // to prevent deadlock when POST body or CGI output exceeds pipe buffer.
    while (_outputPipe[0] != -1 || _errorPipe[0] != -1) {
        fd_set readfds, writefds;
        FD_ZERO(&readfds);
        FD_ZERO(&writefds);
        int maxFd = -1;

        if (_outputPipe[0] != -1) {
            FD_SET(_outputPipe[0], &readfds);
            if (_outputPipe[0] > maxFd) maxFd = _outputPipe[0];
        }
        if (_errorPipe[0] != -1) {
            FD_SET(_errorPipe[0], &readfds);
            if (_errorPipe[0] > maxFd) maxFd = _errorPipe[0];
        }
        // Only register write fd while there is still body data to send
        if (_inputPipe[1] != -1 && bytesWritten < totalBytes) {
            FD_SET(_inputPipe[1], &writefds);
            if (_inputPipe[1] > maxFd) maxFd = _inputPipe[1];
        } else if (_inputPipe[1] != -1) {
            // All body sent — close write end so CGI gets EOF on stdin
            close(_inputPipe[1]); _inputPipe[1] = -1;
        }

        if (time(NULL) - startTime >= _timeout) {
            _killAndWait(_pid);
            throw std::runtime_error("CGI execution timed out");
        }

        struct timeval tv;
        tv.tv_sec  = 1;
        tv.tv_usec = 0;
        int ret = select(maxFd + 1, &readfds, &writefds, NULL, &tv);
        if (ret == -1) {
            if (errno == EINTR) continue;
            break;
        }
        if (ret == 0) continue;

        // Write chunk of body to CGI stdin
        if (_inputPipe[1] != -1 && FD_ISSET(_inputPipe[1], &writefds)) {
            ssize_t written = write(_inputPipe[1],
                                    _body.c_str() + bytesWritten,
                                    totalBytes - bytesWritten);
            if (written > 0)
                bytesWritten += (size_t)written;
            else if (written == -1 && errno != EAGAIN && errno != EINTR) {
                close(_inputPipe[1]); _inputPipe[1] = -1;
            }
        }

        // Drain CGI stdout
        if (_outputPipe[0] != -1 && FD_ISSET(_outputPipe[0], &readfds)) {
            ssize_t n = read(_outputPipe[0], buf, sizeof(buf));
            if (n > 0)       output.append(buf, (size_t)n);
            else if (n == 0) { close(_outputPipe[0]); _outputPipe[0] = -1; }
        }

        // Drain CGI stderr
        if (_errorPipe[0] != -1 && FD_ISSET(_errorPipe[0], &readfds)) {
            ssize_t n = read(_errorPipe[0], buf, sizeof(buf));
            if (n > 0)       errorOutput.append(buf, (size_t)n);
            else if (n == 0) { close(_errorPipe[0]); _errorPipe[0] = -1; }
        }
    }

    // Ensure write end is closed even if body was empty
    if (_inputPipe[1] != -1) { close(_inputPipe[1]); _inputPipe[1] = -1; }

    _rawOutput = output;
    if (!errorOutput.empty())
        std::cerr << "CGI Error Output: " << errorOutput << std::endl;

    // Wait for child with SIGTERM + SIGKILL fallback
    int status = 0;
    while (true) {
        pid_t result = waitpid(_pid, &status, WNOHANG);
        if (result == 0) {
            if (time(NULL) - startTime > _timeout) {
                _killAndWait(_pid);
                throw std::runtime_error("CGI execution timed out");
            }
            usleep(10000);
        } else if (result == _pid) {
            break;
        } else {
            if (errno == EINTR) continue;
            throw std::runtime_error("Failed to wait for CGI child process");
        }
    }

    if (WIFEXITED(status))
        _exitStatus = WEXITSTATUS(status);
    else if (WIFSIGNALED(status))
        _exitStatus = -WTERMSIG(status);
    else
        _exitStatus = -1;
    _parseOutput();
}

char** CGI::_envToArray() {
    char** env = new char*[_envVars.size() + 1];
    int i = 0;
    for (std::map<std::string, std::string>::const_iterator it = _envVars.begin(); it != _envVars.end(); ++it) {
        std::string envVar = it->first + "=" + it->second;
        env[i] = new char[envVar.size() + 1];
        std::strcpy(env[i], envVar.c_str());
        i++;
    }
    env[i] = NULL;
    return env;
}

void CGI::_freeEnvArray(char** env) {
    if (env != NULL) {
        for (int i = 0; env[i] != NULL; i++) {
            delete[] env[i];
        }
        delete[] env;
    }
}

std::string CGI::_readFromPipe(int fd, int timeoutSec) {
    std::string result;
    char buf[4096];
    fd_set readfds;
    struct timeval tv;
    time_t startTime = time(NULL);

    while (true) {
        FD_ZERO(&readfds);
        FD_SET(fd, &readfds);
        tv.tv_sec = 1;
        tv.tv_usec = 0;
        int ret = select(fd + 1, &readfds, NULL, NULL, &tv);
        if (ret == -1) break;
        if (ret == 0) {
            if (time(NULL) - startTime >= timeoutSec) break;
            continue;
        }
        ssize_t n = read(fd, buf, sizeof(buf));
        if (n <= 0) break;
        result.append(buf, n);
    }
    return result;
}

void CGI::_parseOutput() {
    size_t sep = _rawOutput.find("\r\n\r\n");
    size_t skip = 4;
    if (sep == std::string::npos) { sep = _rawOutput.find("\n\n"); skip = 2; }
    if (sep == std::string::npos) return;

    std::string headerBlock = _rawOutput.substr(0, sep);
    _responseBody= _rawOutput.substr(sep + skip);

    // parse each "Key: Value" line into _cgiHeaders map
    std::istringstream stream(headerBlock);
    std::string line;
    while (std::getline(stream, line)) {
        if (!line.empty() && line[line.size()-1] == '\r') line.erase(line.size()-1);
        size_t colon = line.find(": ");
        if (colon != std::string::npos)
            _cgiHeaders[line.substr(0, colon)] = line.substr(colon + 2);
    }
}