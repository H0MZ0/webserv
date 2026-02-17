#include "../include/CGI.hpp"
#include "../include/Server.hpp"
#include "../include/Location.hpp"
#include "../include/Request.hpp"
#include <unistd.h>
#include <cstring>

CGI::CGI() {}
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


    _envVars["GATEWAY_INTERFACE"] = "CGI/1.1";
    _envVars["REQUEST_METHOD"] = req.getMethod();
    _envVars["SERVER_PROTOCOL"] = "HTTP/1.1";
    _envVars["SERVER_NAME"] = srv.getServerName();
    _envVars["SERVER_PORT"] = std::to_string(srv.getPort());
    _envVars["SERVER_SOFTWARE"] = "webserv/1.0";
    _envVars["QUERY_STRING"] = req.getQuery();
    _envVars["SCRIPT_FILENAME"] = loc.getRoot() + req.getScriptPath();
}


void CGI::addEnvVar(const std::string& key, const std::string& value) {
    _envVars[key] = value;
}

// Execution
bool CGI::execute() {                                     // Main execution function
    return false;
}

// Output retrieval
std::string CGI::getOutput() const {                      // Parsed body only
    return _rawOutput;
}

std::string CGI::getRawOutput() const {                   // Full output with headers
    return _rawOutput;
}

std::map<std::string, std::string> CGI::getHeaders() {    // Parsed CGI headers
    return _envVars;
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

void CGI::_closePipes() {                                 // Close all pipes
}

void CGI::_executeChild() {
    dup2(_inputPipe[0], STDIN_FILENO);
    close(_inputPipe[1]);
    close(_outputPipe[0]);
    dup2(_outputPipe[1], STDOUT_FILENO);

    close(_errorPipe[0]);
    dup2(_errorPipe[1], STDERR_FILENO);

    char** env = _envToArray();
    char* const args[] = {const_cast<char*>(_interpreterPath.c_str()), const_cast<char*>(_scriptPath.c_str()), NULL};
    execve(_interpreterPath.c_str(), args, env);
    _freeEnvArray(env);
    exit(1);
}
void CGI::_executeParent() {
    close(_outputPipe[0]);
    close(_inputPipe[1]);
    close(_errorPipe[0]);
    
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
    std::string output = _readFromPipe(_outputPipe[0], _timeout); //Read CGI stdout with timeout
    std::string errorOutput = _readFromPipe(_errorPipe[0], _timeout); //Read CGI stderr with timeout
    _rawOutput = output + errorOutput;
    if (!errorOutput.empty()) // Log CGI errors for debugging
        std::cerr << "CGI Error Output: " << errorOutput << std::endl;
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
    if (env != nullptr) {
        for (int i = 0; env[i] != nullptr; i++) {
            delete[] env[i];
        }
        delete[] env;
    }
}

std::string CGI::_readFromPipe(int fd, int timeoutSec) {
    fd_set readfds;
    struct timeval tv;
    time_t startTime = time(NULL);
    
    
}
void CGI::_parseOutput() {}