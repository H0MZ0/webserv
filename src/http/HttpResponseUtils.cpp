/* ************************************************************************** */
/*  HttpResponseUtils.cpp                                                     */
/*  Helper/utility methods: autoindex generation                              */
/* ************************************************************************** */

#include "HttpResponse.hpp"

std::string HttpResponse::_generateAutoindex(const std::string& directoryPath) 
{
    DIR* dir = opendir(directoryPath.c_str());
    if (!dir) 
        return "";
    
    std::string html = "<html><head><title>Index of " + _request.getUri() + "</title></head><body>";
    html += "<h1>Index of " + _request.getUri() + "</h1><hr><ul>";

    struct dirent* entry;
    while ((entry = readdir(dir)) != NULL) 
    {
        std::string name = entry->d_name;
        html += "<li><a href=\"" + name + (entry->d_type == DT_DIR ? "/" : "") + "\">" + name + "</a></li>";
    }
    closedir(dir);
    html += "</ul><hr></body></html>";
    return html;
}
