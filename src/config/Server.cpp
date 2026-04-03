#include "Server.hpp"

Server::Server()
{
    port = 8000;
    host = "127.0.0.1";
    root = "html";// should be pathin device ;
    serverName = "webServer";
    max_body = 1048576;
    index.push_back("index.html");
}

void Server::parsPort(std::vector<std::string> &token, size_t &i, std::vector<Server> &servers)
{
    i++;
    char *tmp = NULL;
    if (i >= token.size())
        throw std::runtime_error("Expected port number");
    port = std::strtol(token[i].c_str(), &tmp, 10);
    if (*tmp)
        throw std::runtime_error("Invalid port number");
    if (port < 1 || port > 65535)
        throw std::runtime_error("Invalid port range");
    for(size_t j = 0; j < servers.size() ; j++)
    {
        if(servers[j].getport() == port)
            throw std::runtime_error("Duplicate port");
    }
    i++;
    if (i >= token.size() || token[i] != ";")
        throw std::runtime_error("Expected ';' after port");
    i++;
}

void Server::parsHost(std::vector<std::string> &token, size_t &i)
{
    i++;
    if (i >= token.size())
        throw std::runtime_error("Expected host address");
    host = token[i];
    i++;
    if (i >= token.size() || token[i] != ";")
        throw std::runtime_error("Expected ';' after host");
    i++;
}

void Server::parsServerName(std::vector<std::string> &token, size_t &i)
{
    i++;
    if (i >= token.size())
        throw std::runtime_error("Expected server name");
    serverName = "";
    while (i < token.size() && token[i] != ";")
    {
        if (!serverName.empty())
            serverName += " ";
        serverName += token[i];
        i++;
    }
    if (serverName.empty())
        throw std::runtime_error("Expected at least one server name");
    if (i >= token.size() || token[i] != ";")
        throw std::runtime_error("Expected ';' after server_name");
    i++;
}

void Server::parsRoot(std::vector<std::string> &token, size_t &i)
{
    i++;
    if (i >= token.size())
        throw std::runtime_error("Expected root path");
    root = token[i];
    i++;
    if (i >= token.size() || token[i] != ";")
        throw std::runtime_error("Expected ';' after root");
    i++;
}

void Server:: parsErrorPage(std::vector<std::string> &token, size_t &i)
{
    i++;
    if (i >= token.size())
        throw std::runtime_error("Expected error code");
    
    char *endptr;
    int code = std::strtol(token[i].c_str(), &endptr, 10);
    if (*endptr != '\0' || code < 400 || code > 599)
        throw std::runtime_error("Invalid error code in error_page directive");

    i++;
    if (i >= token.size() || token[i] == ";")
        throw std::runtime_error("Expected error page path");
    
    std::string pagePath = token[i];

    i++;
    if (i >= token.size() || token[i] != ";")
        throw std::runtime_error("Expected ';' after error_page");

    errorPages[code] = pagePath;
    i++;
}

void Server::parsMaxBody(std::vector<std::string> &token, size_t &i)
{
    i++;
    if (i >= token.size())
        throw std::runtime_error("Expected max body size");  
    std::string value = token[i];
    char *ptr = NULL;
    long size = std::strtol(value.c_str(), &ptr, 10);
    long multiplier = 1;
    if (*ptr != '\0')
    {
        if ((*ptr == 'M' || *ptr == 'm') && *(ptr + 1) == '\0')
            multiplier = 1024 * 1024;
        else if ((*ptr == 'K' || *ptr == 'k') && *(ptr + 1) == '\0')
            multiplier = 1024;
        else
            throw std::runtime_error("Invalid max body size unit");
    }
    // if (size <= 0 || (static_cast<size_t>(size) * multiplier) > 10485760)
    //     throw std::runtime_error("Invalid max body size (Limit is 10MB)");
    max_body = size * multiplier;
    i++;
    if (i >= token.size() || token[i] != ";")
        throw std::runtime_error("Expected ';' after client_max_body_size");
    i++;
}

void Server::parsIndex(std::vector<std::string> &token, size_t &i)
{
    i++;
    if (i >= token.size())
        throw std::runtime_error("Expected index file");
    index.clear();
    while (i < token.size() && token[i] != ";")
    {
        index.push_back(token[i]);
        i++;
    }
    if (index.empty())
        throw std::runtime_error("Expected at least one index file");
    if (i >= token.size() || token[i] != ";")
        throw std::runtime_error("Expected ';' after index");
    i++; 
}

void Server::parsLocation(std::vector<std::string> &token, size_t &i)
{
    Location loc;
    bool isValid = loc.parsPath(token, i, *this);
    while (i < token.size() && token[i] != "}")
    {
        if (token[i] == "root")
            loc.parsRoot(token, i);
        else if (token[i] == "allow_methods")
            loc.parsAllowMethods(token, i);
        else if (token[i] == "autoindex")
            loc.parsAutoIndex(token, i);
        else if (token[i] == "index")
            loc.parsIndex(token, i);
        else if (token[i] == "return")
            loc.parsRedirection(token, i);
        else if (token[i] == "upload_store")
            loc.parsUploadStore(token, i);
        else if (token[i] == "cgi_pass")
            loc.parsCgiPass(token, i);
        else if (token[i] == "client_max_body_size")
            loc.parsMaxBody(token, i);
        else
            throw std::runtime_error("Unexpected directive in location: " + token[i]);
    }
    if (i >= token.size() || token[i] != "}")
        throw std::runtime_error("Expected '}' to close location block");
    i++;
    if (isValid)
        location.push_back(loc);
}


int& Server::getport()
{
    return port;
}

std::string& Server::gethost()
{
    return host;
}

std::string& Server::getservername()
{
    return serverName;
}

std::string& Server::getroot()
{
    return root;
}

unsigned long& Server::getmaxBody()
{
    return max_body;
}

std::vector<std::string>& Server::getindex()
{
    return index;
}

std::vector<Location>& Server::getlocation()
{
    return location;
}

std::map<int, std::string>& Server::geterrorpages()
{
    return errorPages;
}


