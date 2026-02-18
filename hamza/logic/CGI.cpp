#include "../include/CGI.hpp"
#include "../include/Server.hpp"
#include "../include/Location.hpp"
#include "../include/Request.hpp"
#include <unistd.h>
#include <cstring>
#include <cctype>
#include <cerrno>
#include <cstdlib>
#include <sstream>

CGI::CGI()
    : _pid(-1),
      _exitStatus(0),
      _timeout(30)
{
    _inputPipe[0]  = _inputPipe[1]  = -1;
    _outputPipe[0] = _outputPipe[1] = -1;
    _errorPipe[0]  = _errorPipe[1]  = -1;
}

CGI::CGI(const CGI& other)
    : _envVars(other._envVars),
      _scriptPath(other._scriptPath),
      _interpreterPath(other._interpreterPath),
      _body(other._body),
      _pid(-1),
      _exitStatus(other._exitStatus),
      _timeout(other._timeout),
      _rawOutput(other._rawOutput),
      _parsedBody(other._parsedBody),
      _parsedHeaders(other._parsedHeaders)
{
    // Do not copy pipe fds — they belong to the original process
    _inputPipe[0]  = _inputPipe[1]  = -1;
    _outputPipe[0] = _outputPipe[1] = -1;
    _errorPipe[0]  = _errorPipe[1]  = -1;
}

CGI& CGI::operator=(const CGI& other)
{
    if (this != &other) {
        _envVars         = other._envVars;
        _scriptPath      = other._scriptPath;
        _interpreterPath = other._interpreterPath;
        _body            = other._body;
        _pid             = -1;
        _exitStatus      = other._exitStatus;
        _timeout         = other._timeout;
        _rawOutput       = other._rawOutput;
        _parsedBody      = other._parsedBody;
        _parsedHeaders   = other._parsedHeaders;
        _inputPipe[0]  = _inputPipe[1]  = -1;
        _outputPipe[0] = _outputPipe[1] = -1;
        _errorPipe[0]  = _errorPipe[1]  = -1;
    }
    return *this;
}

CGI::~CGI() {}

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

    // Standard CGI meta-variables
    _envVars["GATEWAY_INTERFACE"] = "CGI/1.1";
    _envVars["SERVER_PROTOCOL"]   = "HTTP/1.1";
    _envVars["SERVER_SOFTWARE"]   = "webserv/1.0";
    _envVars["SERVER_NAME"]       = srv.getServerName();
    { std::ostringstream oss; oss << srv.getPort(); _envVars["SERVER_PORT"] = oss.str(); }
    _envVars["REQUEST_METHOD"]    = req.getMethod();
    _envVars["QUERY_STRING"]      = req.getQuery();
    _envVars["SCRIPT_FILENAME"]   = loc.getRoot() + req.getScriptPath();

    // CONTENT_TYPE — from request header
    _envVars["CONTENT_TYPE"]   = req.getContentType();

    // CONTENT_LENGTH — size of the request body
    { std::ostringstream oss; oss << req.getBody().size(); _envVars["CONTENT_LENGTH"] = oss.str(); }

    // REMOTE_ADDR — client IP address
    _envVars["REMOTE_ADDR"]    = req.getClientIP();

    // SCRIPT_NAME — virtual path to the script
    _envVars["SCRIPT_NAME"]    = req.getScriptPath();

    // PATH_INFO — extra path after the script name
    _envVars["PATH_INFO"]      = req.getPathInfo();

    // HTTP_* — one variable per request header (uppercase, dashes to underscores)
    const std::map<std::string, std::string>& headers = req.getHeaders();
    for (std::map<std::string, std::string>::const_iterator it = headers.begin();
         it != headers.end(); ++it)
    {
        std::string key = "HTTP_";
        for (size_t i = 0; i < it->first.size(); ++i) {
            char c = it->first[i];
            key += (c == '-') ? '_' : static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        }
        _envVars[key] = it->second;
    }
}


void CGI::addEnvVar(const std::string& key, const std::string& value) {
    _envVars[key] = value;
}

void CGI::_parseOutput() {
    _parsedHeaders.clear();
    _parsedBody.clear();

    // Find the blank line separating headers from body
    size_t headerEnd;
    size_t bodyStart;

    headerEnd = _rawOutput.find("\r\n\r\n");
    if (headerEnd != std::string::npos) {
        bodyStart = headerEnd + 4;
    } else {
        headerEnd = _rawOutput.find("\n\n");
        if (headerEnd == std::string::npos) {
            // No headers at all — treat entire output as body
            _parsedBody = _rawOutput;
            return;
        }
        bodyStart = headerEnd + 2;
    }

    // Body is everything after the blank line
    _parsedBody = _rawOutput.substr(bodyStart);

    // Parse header section line by line
    std::string headerSection = _rawOutput.substr(0, headerEnd);
    size_t pos = 0;
    while (pos < headerSection.size()) {
        // Find end of this line
        size_t lineEnd = headerSection.find('\n', pos);
        if (lineEnd == std::string::npos)
            lineEnd = headerSection.size();

        std::string line = headerSection.substr(pos, lineEnd - pos);
        // Strip trailing \r
        if (!line.empty() && line[line.size() - 1] == '\r')
            line.erase(line.size() - 1);

        // Split on first ':'
        size_t colon = line.find(':');
        if (colon != std::string::npos) {
            std::string key   = line.substr(0, colon);
            std::string value = line.substr(colon + 1);
            // Trim leading whitespace from value
            size_t valStart = value.find_first_not_of(" \t");
            if (valStart != std::string::npos)
                value = value.substr(valStart);
            else
                value.clear();
            _parsedHeaders[key] = value;
        }
        pos = lineEnd + 1;
    }
}

// Execution
bool CGI::execute() {  
    _setupPipes();
    _pid = fork();
    if (_pid == 0) {
        _executeChild();
    } else if (_pid > 0) {
        _executeParent();
        _parseOutput();
        return true;
    } else {
        _closePipes();
        throw std::runtime_error("Failed to fork CGI process");
    }
    return false;
}

// Output retrieval
std::string CGI::getOutput() const {                      // Parsed body only
    return _parsedBody;
}

std::string CGI::getRawOutput() const {                   // Full output with headers
    return _rawOutput;
}

std::map<std::string, std::string> CGI::getHeaders() {    // Parsed CGI headers
    return _parsedHeaders;
}

int CGI::getExitStatus() const {
    return _exitStatus;
}



void CGI::_setupPipes() { 
    if (pipe(_inputPipe) == -1 || pipe(_outputPipe) == -1 || pipe(_errorPipe) == -1) {
        throw std::runtime_error("Failed to create pipes");
    }
    fcntl(_outputPipe[0], F_SETFL, O_NONBLOCK);
    fcntl(_errorPipe[0], F_SETFL, O_NONBLOCK);
}

void CGI::_closePipes() {
    close(_inputPipe[0]);
    close(_inputPipe[1]);
    close(_outputPipe[0]);
    close(_outputPipe[1]);
    close(_errorPipe[0]);
    close(_errorPipe[1]);
}

void CGI::_executeChild() {
    // Redirect stdin from input pipe
    if (dup2(_inputPipe[0], STDIN_FILENO) == -1)   std::exit(1);
    // Redirect stdout to output pipe
    if (dup2(_outputPipe[1], STDOUT_FILENO) == -1) std::exit(1);
    // Redirect stderr to error pipe
    if (dup2(_errorPipe[1], STDERR_FILENO) == -1)  std::exit(1);

    // Close all original pipe fds — already duplicated above
    close(_inputPipe[0]);  close(_inputPipe[1]);
    close(_outputPipe[0]); close(_outputPipe[1]);
    close(_errorPipe[0]);  close(_errorPipe[1]);

    char** env = _envToArray();
    char* const args[] = {
        const_cast<char*>(_interpreterPath.c_str()),
        const_cast<char*>(_scriptPath.c_str()),
        NULL
    };
    execve(_interpreterPath.c_str(), args, env);
    _freeEnvArray(env);
    std::exit(1); // execve only returns on failure
}
void CGI::_executeParent() {
    // Close child-side pipe ends in the parent
    close(_inputPipe[0]);
    close(_outputPipe[1]);
    close(_errorPipe[1]);
    
    if (!_body.empty()) {
        ssize_t bytesWritten = 0;
        ssize_t total_byts = _body.size();
        // Write POST data to CGI stdin
        while (bytesWritten < total_byts) {
            ssize_t written = write (_inputPipe[1], _body.c_str() + bytesWritten, total_byts - bytesWritten);
            if (written == -1) {
                if (errno == EINTR) continue;
                throw std::runtime_error("Failed to write to CGI stdin");
            }
            bytesWritten += written;
        }
    }
    close(_inputPipe[1]);
    // Read stdout only into _rawOutput — stderr must NOT be mixed in,
    // it would corrupt the CGI header/body format
    _rawOutput = _readFromPipe(_outputPipe[0], _timeout);
    std::string errorOutput = _readFromPipe(_errorPipe[0], _timeout);
    if (!errorOutput.empty())
        std::cerr << "CGI stderr: " << errorOutput << std::endl;
    time_t startTime = time(NULL);
    int status;
    bool childFinished = false;
    while (!childFinished){
        pid_t result = waitpid(_pid, &status, WNOHANG);
        if (result == 0) {
            if (time(NULL) - startTime > _timeout) {
                kill(_pid, SIGTERM);
                throw std::runtime_error("CGI execution timed out");
            }
        } else if (result == _pid) {
            childFinished = true;
        } else {
            throw std::runtime_error("Failed to wait for CGI child process");
        }
    }
    _exitStatus = WEXITSTATUS(status);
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
    char buffer[4096];
    time_t startTime = time(NULL);

    while (true) {
        // Check overall timeout
        if (time(NULL) - startTime > timeoutSec)
            throw std::runtime_error("CGI output read timed out");

        fd_set readfds;
        struct timeval tv;
        FD_ZERO(&readfds);
        FD_SET(fd, &readfds);
        tv.tv_sec  = 1;   // 1-second poll interval
        tv.tv_usec = 0;

        int ret = select(fd + 1, &readfds, NULL, NULL, &tv);
        if (ret < 0) {
            if (errno == EINTR) continue;
            throw std::runtime_error("Failed to select on CGI pipe");
        }
        if (ret == 0)
            continue; // Timeout slice, loop back to check overall timeout

        ssize_t bytesRead = read(fd, buffer, sizeof(buffer));
        if (bytesRead > 0) {
            result.append(buffer, bytesRead);
        } else if (bytesRead == 0) {
            break; // EOF — pipe closed by child
        } else {
            if (errno == EINTR) continue;
            throw std::runtime_error("Failed to read from CGI pipe");
        }
    }
    return result;
}
