#include "../include/Config.hpp"
#include "../include/Server.hpp"
#include "../include/Location.hpp"
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <algorithm>
#include <cstdlib>

// ─── helpers ────────────────────────────────────────────────────────────────

std::string Config::trim(const std::string& s) {
    size_t start = s.find_first_not_of(" \t\r\n");
    if (start == std::string::npos) return "";
    size_t end = s.find_last_not_of(" \t\r\n");
    return s.substr(start, end - start + 1);
}

size_t Config::parseSize(const std::string& s) {
    size_t val = (size_t)std::atol(s.c_str());
    if (s.empty()) return val;
    char last = s[s.size() - 1];
    if (last == 'k' || last == 'K') val *= 1024;
    else if (last == 'm' || last == 'M') val *= 1024 * 1024;
    else if (last == 'g' || last == 'G') val *= 1024 * 1024 * 1024;
    return val;
}

// Remove trailing ';' or '{' from a token
static std::string stripSep(const std::string& s) {
    if (!s.empty() && (s[s.size()-1] == ';' || s[s.size()-1] == '{'))
        return s.substr(0, s.size()-1);
    return s;
}

// Split a line into whitespace-separated tokens, strip trailing ';'
static std::vector<std::string> tokenize(const std::string& line) {
    std::vector<std::string> tokens;
    std::istringstream ss(line);
    std::string tok;
    while (ss >> tok) {
        if (tok == "#") break;         // inline comment
        // remove trailing semicolon from the last meaningful token
        if (!tok.empty() && tok[tok.size()-1] == ';')
            tok = tok.substr(0, tok.size()-1);
        if (!tok.empty())
            tokens.push_back(tok);
    }
    return tokens;
}

// ─── Location block parser ──────────────────────────────────────────────────

static Location parseLocation(std::istream& in, const std::string& path) {
    Location loc;
    loc.setPath(path);

    std::string line;
    while (std::getline(in, line)) {
        std::string trimmed = Config::trim(line);
        if (trimmed.empty() || trimmed[0] == '#') continue;
        if (trimmed == "}") break;

        std::vector<std::string> toks = tokenize(trimmed);
        if (toks.empty()) continue;

        std::string key = toks[0];

        if (key == "root" && toks.size() >= 2)
            loc.setRoot(toks[1]);
        else if (key == "index") {
            for (size_t i = 1; i < toks.size(); i++)
                loc.addIndexFile(toks[i]);
        }
        else if (key == "autoindex" && toks.size() >= 2)
            loc.setAutoIndex(toks[1] == "on");
        else if (key == "client_max_body_size" && toks.size() >= 2)
            loc.setClientMaxBodySize(Config::parseSize(toks[1]));
        else if (key == "upload_store" && toks.size() >= 2) {
            loc.setUploadEnabled(true);
            loc.setUploadDir(toks[1]);
        }
        else if (key == "upload_enable" && toks.size() >= 2)
            loc.setUploadEnabled(toks[1] == "on");
        else if (key == "return" && toks.size() >= 3) {
            int code = std::atoi(toks[1].c_str());
            loc.setRedirect(code, toks[2]);
        }
        else if (key == "return" && toks.size() == 2) {
            // "return 301;" without target — ignore or keep as-is
            loc.setRedirect(std::atoi(toks[1].c_str()), "");
        }
        else if (key == "limit_except" || key == "methods" || key == "allow_methods") {
            // Collect all method tokens until optional '}'
            std::vector<std::string> methods;
            for (size_t i = 1; i < toks.size(); i++) {
                std::string m = stripSep(toks[i]);
                if (!m.empty() && m != "{" && m != "}")
                    methods.push_back(m);
            }
            if (!methods.empty())
                loc.setAllowedMethods(methods);
        }
        else if (key == "cgi" && toks.size() >= 3)
            loc.addCgiExtension(toks[1], toks[2]);
        else if (key == "cgi_path" && toks.size() >= 3)
            loc.addCgiExtension(toks[1], toks[2]);
    }
    return loc;
}

// ─── Server block parser ────────────────────────────────────────────────────

static Server parseServer(std::istream& in) {
    Server srv;
    std::string line;

    while (std::getline(in, line)) {
        std::string trimmed = Config::trim(line);
        if (trimmed.empty() || trimmed[0] == '#') continue;
        if (trimmed == "}") break;

        std::vector<std::string> toks = tokenize(trimmed);
        if (toks.empty()) continue;

        std::string key = toks[0];

        if (key == "listen" && toks.size() >= 2) {
            // support "listen 8080" or "listen 0.0.0.0:8080"
            std::string val = toks[1];
            size_t colon = val.rfind(':');
            if (colon != std::string::npos) {
                srv.setHost(val.substr(0, colon));
                srv.setPort(std::atoi(val.substr(colon + 1).c_str()));
            } else {
                srv.setPort(std::atoi(val.c_str()));
            }
        }
        else if (key == "server_name" && toks.size() >= 2)
            srv.setServerName(toks[1]);
        else if (key == "host" && toks.size() >= 2)
            srv.setHost(toks[1]);
        else if (key == "root" && toks.size() >= 2)
            srv.setRoot(toks[1]);
        else if (key == "index") {
            for (size_t i = 1; i < toks.size(); i++)
                srv.addIndexFile(toks[i]);
        }
        else if (key == "client_max_body_size" && toks.size() >= 2)
            srv.setClientMaxBodySize(Config::parseSize(toks[1]));
        else if (key == "error_page" && toks.size() >= 3) {
            // "error_page 404 /404.html;" — can list multiple codes
            std::string pagePath = toks[toks.size() - 1];
            for (size_t i = 1; i + 1 < toks.size(); i++)
                srv.setErrorPage(std::atoi(toks[i].c_str()), pagePath);
        }
        else if (key == "location" && toks.size() >= 2) {
            // strip trailing '{' if on same line
            std::string locPath = stripSep(toks[1]);
            // consume the '{' if it was a separate token
            std::string rest = Config::trim(line);
            if (rest.find('{') == std::string::npos) {
                // opening brace on next line — skip it
                std::string brace;
                while (std::getline(in, brace)) {
                    if (Config::trim(brace).find('{') != std::string::npos)
                        break;
                }
            }
            Location loc = parseLocation(in, locPath);
            // inherit server root if location root wasn't set
            if (loc.getRoot() == "/var/www/html" && !srv.getRoot().empty())
                loc.setRoot(srv.getRoot());
            srv.addLocation(loc);
        }
    }
    return srv;
}

// ─── Top-level parser ───────────────────────────────────────────────────────

std::vector<Server> Config::parse(const std::string& filename) {
    std::ifstream file(filename.c_str());
    if (!file.is_open())
        throw std::runtime_error("Cannot open config file: " + filename);

    std::vector<Server> servers;
    std::string line;

    while (std::getline(file, line)) {
        std::string trimmed = trim(line);
        if (trimmed.empty() || trimmed[0] == '#') continue;

        std::vector<std::string> toks = tokenize(trimmed);
        if (toks.empty()) continue;

        if (toks[0] == "server") {
            // skip to opening '{'
            std::string rest = trimmed;
            if (rest.find('{') == std::string::npos) {
                while (std::getline(file, line)) {
                    if (trim(line).find('{') != std::string::npos) break;
                }
            }
            servers.push_back(parseServer(file));
        }
    }

    if (servers.empty())
        throw std::runtime_error("No server blocks found in config file");

    return servers;
}
