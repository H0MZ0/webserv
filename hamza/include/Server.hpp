#ifndef SERVER_HPP
#define SERVER_HPP

#include <iostream>
#include <string>
#include <vector>

class Server {
    public:
        std::string getServerName() const { return "localhost"; }
        int getPort() const { return 8080; }
};


#endif