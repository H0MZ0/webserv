#ifndef CGI_HPP
#define CGI_HPP

#include "Request.hpp"
#include "Server.hpp"
#include "Location.hpp"

#include <unistd.h>
#include <sys/wait.h>
#include <sys/select.h>
#include <fcntl.h>
#include <map>
#include <string>
#include <stdexcept>
#include <ctime>
#include <csignal>
#include <iostream>

class CGI {
private:
    std::map<std::string, std::string> _envVars;       // CGI environment variables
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
    std::string _parsedBody;                           // Parsed body after separating headers
    std::map<std::string,std::string> _parsedHeaders;  // Parsed headers from CGI output
    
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

#endif