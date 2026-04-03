#include "Location.hpp"

Location::Location() : path(""), root(""), uploadStore(""), autoindex(false), has_max_body(false), max_body(1048576)
{
    redirection.first = 0;
    redirection.second = "";
    allowMethods.push_back("GET");
    // cgiPass.push_back("");
}

bool Location::parsPath(std::vector<std::string> &token, size_t &i, Server& server)
{
    bool result = true;
    i++;
    if (i >= token.size())
        throw std::runtime_error("Expected path value");
    std::string locationPath = token[i];
    if (locationPath[0] != '/')
        throw std::runtime_error("Location path must start with '/'");
    std::vector<Location>& locations = server.getlocation();
    for(size_t j = 0; j < locations.size(); j++)
    {
        if(locations[j].getpath() == locationPath)
        {
            result = false;
            break;
        }
    }
    path = token[i];
    i++;
    if (i >= token.size() || token[i] != "{")
        throw std::runtime_error("Expected '{' after location path");
    i++;
    return result;
}

void Location::parsRoot(std::vector<std::string> &token, size_t &i)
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

void Location::parsAllowMethods(std::vector<std::string> &token, size_t &i)
{
    i++;
    if (i >= token.size())
        throw std::runtime_error("Expected HTTP method");
    allowMethods.clear();
    while (i < token.size() && token[i] != ";")
    {
        if (token[i] != "GET" && token[i] != "POST" && token[i] != "DELETE")
            throw std::runtime_error("Invalid HTTP method: " + token[i]);
        allowMethods.push_back(token[i]);
        i++;
    }
    if (allowMethods.empty())
        throw std::runtime_error("Expected at least one HTTP method");
    if (i >= token.size() || token[i] != ";")
        throw std::runtime_error("Expected ';' after allow_methods");
    i++; 
}

void Location::parsAutoIndex(std::vector<std::string> &token, size_t &i)
{
    i++;
    if (i >= token.size())
        throw std::runtime_error("Expected autoindex value");
    if (token[i] == "on")
        autoindex = true;
    else if (token[i] == "off")
        autoindex = false;
    else
        throw std::runtime_error("autoindex must be 'on' or 'off'");
    i++;
    if (i >= token.size() || token[i] != ";")
        throw std::runtime_error("Expected ';' after autoindex");
    i++; 
}

void Location::parsIndex(std::vector<std::string> &token, size_t &i)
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

void Location::parsRedirection(std::vector<std::string> &token, size_t &i)
{
    i++;
    char *tmp = NULL;
    if (i >= token.size())
        throw std::runtime_error("Expected redirect status code");
    int code = std::strtol(token[i].c_str(), &tmp, 10);
    if (*tmp)
        throw std::runtime_error("Invalid redirect number");
    if (code != 301 && code != 302 && code != 303 && code != 307 && code != 308)
        throw std::runtime_error("Invalid redirect status code");
    i++;
    if (i >= token.size())
        throw std::runtime_error("Expected redirect URL");
    redirection.first = code;
    redirection.second = token[i];
    i++;
    if (i >= token.size() || token[i] != ";")
        throw std::runtime_error("Expected ';' after return");
    i++; 
}

void Location::parsUploadStore(std::vector<std::string> &token, size_t &i)
{
    i++;
    if (i >= token.size())
        throw std::runtime_error("Expected upload store path");
    uploadStore = token[i];
    i++;
    if (i >= token.size() || token[i] != ";")
        throw std::runtime_error("Expected ';' after upload_store");
    i++; 
}


void Location::parsCgiPass(std::vector<std::string> &token, size_t &i)
{
    i++;
    if (i >= token.size() || token[i] == ";")
        throw std::runtime_error("Expected CGI file extension (e.g., .php)");
    i++;
    if (i >= token.size() || token[i] == ";")
        throw std::runtime_error("Expected CGI handler executable path");    
    cgiPass[token[i - 1]] = token[i];
    i++;
    if (i >= token.size() || token[i] != ";")
        throw std::runtime_error("Expected ';' after cgi_pass");
    i++;
}

std::string& Location::getpath()
{
    return path;
}

std::string& Location::getroot()
{
    return root;
}

std::string& Location::getuploadstore()
{
    return uploadStore; 
}

std::map<std::string, std::string>& Location::getcgipass()
{
    return cgiPass;
}

std::vector<std::string>& Location::getallowmethods()
{
    return allowMethods;
}

std::vector<std::string>& Location::getindex()
{
    return index;
}

std::pair<int, std::string>& Location::getredirection()
{
    return redirection;
}

bool &Location::getautoindex()
{
    return autoindex;
}

void Location::fillDefaults(Server& server)
{
    if (root.empty())
        root = server.getroot();
    if (index.empty())
        index = server.getindex();
    if (!has_max_body)
        max_body = server.getmaxBody();
}
void Location::parsMaxBody(std::vector<std::string> &token, size_t &i)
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
    max_body = size * multiplier;
    has_max_body = true;
    i++;
    if (i >= token.size() || token[i] != ";")
        throw std::runtime_error("Expected ';' after client_max_body_size");
    i++;
}

unsigned long& Location::getmaxBody()
{
    return max_body;
}

bool Location::hasMaxBody() const
{
    return has_max_body;
}
