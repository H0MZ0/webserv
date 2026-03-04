#ifndef ROUTER_HPP
#define ROUTER_HPP

#include "Response.hpp"
#include "Request.hpp"
#include "Server.hpp"
#include "Location.hpp"

class Router{
    private:

    public:
        Response runCGI(const Request& req, const Server& srv, const Location& loc);
        Response handleRequest(const Request& req, const Server& srv);
        
};


#endif