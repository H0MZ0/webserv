#include "Server.hpp"

void    parServerContent(std::vector<std::string> &token, size_t &i, std::vector<Server> &servers)
{
    if(token[i] != "{")
        throw std::runtime_error("Exepted {");
    i++;
    Server server;
    while(i < token.size() && token[i] != "}")
    {
        if(token[i] == "listen")
            server.parsPort(token, i, servers);
        else if(token[i] == "host")
            server.parsHost(token ,i);
        else if(token[i] == "server_name")
            server.parsServerName(token,i);
        else if(token[i] == "root")
            server.parsRoot(token, i);
        else if(token[i] == "index")
            server.parsIndex(token, i);
        else if(token[i] == "error_page")
            server.parsErrorPage(token, i);
        else if(token[i] == "client_max_body_size")
            server.parsMaxBody(token, i);
        else if(token[i] == "location")
            server.parsLocation(token, i);
        else
            throw std::runtime_error("Unnexepted element");
    }
    if(i >= token.size() || token[i] != "}")
        throw std::runtime_error("Exepted }");
    if (server.getlocation().empty())
    {
        Location defaultLoc;
        defaultLoc.getpath() = "/";
        defaultLoc.getallowmethods().push_back("GET");
        server.getlocation().push_back(defaultLoc);
    }
    i++;
    servers.push_back(server); 
}

void    parServer(std::vector<std::string> &token, std::vector<Server> &servers)
{
    size_t i = 0;
    while(i < token.size() && i < 1000)
    {
        if(token[i] == "server")
        {
            i++;
            parServerContent(token, i, servers);
        }
        else
            throw std::runtime_error("Unexpected token: " + token[i]);
    }
}

void    tokenFile(std::string file, std::vector<std::string> &token)
{
    size_t i = 0;
    int j = -1;

    while(i < file.length())
    {
        if(file[i] == '#')
        {
            while(i < file.length() && file[i] != '\n')
                i++;
            continue;
        }
        if(file[i] != 32 && (file[i] < 9 || file[i] > 13))
        {
            if(i == 0 || file[i - 1] == 32 || (file[i - 1] >= 9 && file[i - 1] <= 13)
                || file[i - 1] == '}' || file[i - 1] == ';' || file[i - 1] == '{'
                    || file[i] == ';' || file[i] == '{' || file[i] == '}')
            {
                token.push_back("");
                j++;
            }
            token[j] += file[i];
        }
        i++;
    }
}


void parsingConfigFile(std::string path, std::vector<Server> &servers)
{
    std::ifstream ifile(path.c_str());
    std::vector<std::string> token;
    char c;
    std::string file;

    if(!ifile.is_open())
    {
        std::cout << "can't open file !";
        return ;
    }
    while(ifile.read(&c, 1))
        file += c;
    tokenFile(file, token);
    parServer(token, servers);
    if (servers.empty())
    {
        Server defaultServer;
        Location defaultLoc; 
        defaultLoc.getpath() = "/";
        defaultLoc.getallowmethods().push_back("GET");
        defaultServer.getlocation().push_back(defaultLoc); 
        servers.push_back(defaultServer);
    }
}

