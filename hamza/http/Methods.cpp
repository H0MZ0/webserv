// Methods.cpp — HTTP method validation utilities
#include "../include/Request.hpp"
#include <string>

// Returns true if the given method string is a recognised HTTP/1.1 method.
bool isValidMethod(const std::string& method) {
    return method == "GET"     ||
           method == "POST"    ||
           method == "DELETE"  ||
           method == "HEAD"    ||
           method == "PUT"     ||
           method == "OPTIONS";
}

// Returns true if the method is one of the three mandated by the project spec.
bool isImplementedMethod(const std::string& method) {
    return method == "GET" || method == "POST" || method == "DELETE";
}
