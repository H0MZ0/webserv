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
                server.parsPort(token, i);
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

void parsingConfigFile(std::string path)
{
    std::cout << "path: " << path.c_str() << std::endl;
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
    std::vector<Server> servers;
    parServer(token, servers);
    size_t i = 0;
    size_t j = 0;
    // while(i < servers.size())
    // {
    //     std::cout << "----SERVER " << i + 1 << "----\n";
    //     std::cout << "PORT : " <<  servers[i].getport() << std::endl;
    //     std::cout << "HOST : " << servers[i].gethost() << std::endl;
    //     std::cout << "ROOT : " << servers[i].getroot() << std::endl;
    //     std::cout << "SERVERNAME : " << servers[i].getservername() << std::endl;
    //     std::cout << "MAXBODY : " << servers[i].getmaxBody() << std::endl;
    //     std::cout << "ERROR PAGES : " ;
    //     std::map<int, std::string> map = servers[i].geterrorpage();
    //     std::map<int, std::string>::const_iterator it;
    //     for (it = map.begin(); it != map.end(); ++it)
    //     {
    //         std::cout << it->first << " = " << it->second << std::endl;
    //     }
    //     std::cout << "INDEX : ";
    //     std::vector<std::string> tmp = servers[i].getindex();
    //     while(j < tmp.size())
    //     {
    //         if(j == 0)
    //             std::cout << tmp[j] << std::endl;
    //         else
    //             std::cout << " - " << tmp[j] << std::endl;
    //         j++;
    //     }
    //     j = 0;
    //     size_t k = 0;
    //     std::vector<Location> tmp1 = servers[i].getlocation();
    //     std::vector<std::string> tmp2;
    //     while(j < tmp1.size())
    //     {
    //         std::cout << "\n--LOCATION " << j + 1 << "--\n";
    //         std::cout << "PATH : " << tmp1[j].getpath() << std::endl;
    //         std::cout << "ROOT : " << tmp1[j].getroot() << std::endl;
    //         std::cout << "UPLOADSTORE : " << tmp1[j].getuploadstore() << std::endl;
    //         std::cout << "CGIPASS : " << tmp1[j].getcgipass() << std::endl;
    //         std::cout << "ALLOWMETHODS : " << tmp1[j].getcgipass() << std::endl;
    //         tmp2 =  tmp1[j].getallowmethods();
    //         while(k < tmp2[k].size())
    //         {
    //             if(k == 0)
    //                 std::cout << tmp2[k];
    //             else
    //                 std::cout << " - " << tmp2[k];
    //             k++;
    //         }
    //         k = 0;
    //         tmp2 =  tmp1[j].getindex();
    //         std::cout << "\nINDEX : " << tmp1[j].getcgipass();
    //         while(k < tmp2[k].size())
    //         {
    //             if(k == 0)
    //                 std::cout << tmp2[k];
    //             else
    //                 std::cout << " - " << tmp2[k];
    //             k++;
    //         }
    //         std::cout << "\nRETURN : STATUS  " << (tmp1[j].getredirection()).first << " - LINK : " << (tmp1[j].getredirection()).second << std::endl;
    //         j++;
    //     }
    //     i++;
    // }
    std::cout << "\n✅ Parsed " << servers.size() << " server(s)\n";
}

int main(int ac, char **av)
{
    if(ac != 2)
    {
        std::cerr << "Usage: " << av[0] << " <config_file>\n";
        return 1;
    }
    
    try
    {
        parsingConfigFile(av[1]);
    }
    catch(const std::exception &e)
    {
        std::cerr << "❌ Error: " << e.what() << '\n';
        return 1;
    }
    
    return 0;
}