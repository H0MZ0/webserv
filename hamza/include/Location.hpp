#ifndef LOCATION_HPP
#define LOCATION_HPP


#include <iostream>
#include <string>
#include <vector>

class Location {
    public:
        std::string getRoot() const { return "/var/www/html"; }
        std::vector<std::string> getIndexFiles() const { return std::vector<std::string>(); }
        std::vector<std::string> getAllowedMethods() const { return std::vector<std::string>(); }
        bool isAutoIndexEnabled() const { return false; }
};

#endif
