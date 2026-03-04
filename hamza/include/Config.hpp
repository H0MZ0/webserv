#ifndef CONFIG_HPP
#define CONFIG_HPP

#include "Server.hpp"
#include <string>
#include <vector>
#include <fstream>
#include <sstream>
#include <stdexcept>

class Config {
public:
    // Parse a webserv.conf file and return a vector of configured servers
    static std::vector<Server> parse(const std::string& filename);

    static std::string trim(const std::string& s);
    static size_t      parseSize(const std::string& s);  // "10m" -> 10485760
};

#endif
