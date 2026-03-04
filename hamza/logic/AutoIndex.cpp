#include "../include/Response.hpp"
#include <dirent.h>
#include <sys/stat.h>
#include <sstream>
#include <string>
#include <vector>
#include <algorithm>
#include <ctime>

struct DirEntry {
    std::string name;
    bool        isDir;
    off_t       size;
    time_t      mtime;
};

static bool cmpEntries(const DirEntry& a, const DirEntry& b) {
    // Directories first, then sort alphabetically
    if (a.isDir != b.isDir) return a.isDir > b.isDir;
    return a.name < b.name;
}

// Format file size as human-readable string
static std::string fmtSize(off_t bytes) {
    std::ostringstream oss;
    if (bytes < 1024)       oss << bytes << " B";
    else if (bytes < 1024*1024) oss << bytes/1024 << " KB";
    else                    oss << bytes/(1024*1024) << " MB";
    return oss.str();
}

// Format mtime as "YYYY-MM-DD HH:MM"
static std::string fmtTime(time_t t) {
    char buf[32];
    struct tm* tm_info = localtime(&t);
    if (!tm_info) return "-";
    strftime(buf, sizeof(buf), "%Y-%m-%d %H:%M", tm_info);
    return std::string(buf);
}

// Generate an HTML directory listing for uri pointing to dirPath.
Response buildAutoIndex(const std::string& uri, const std::string& dirPath) {
    DIR* dir = opendir(dirPath.c_str());
    if (!dir)
        return Response(403, "Cannot open directory", "text/plain");

    std::vector<DirEntry> entries;
    struct dirent* ent;
    while ((ent = readdir(dir)) != NULL) {
        std::string name = ent->d_name;
        if (name == ".") continue;   // skip self; keep ".."

        DirEntry e;
        e.name = name;

        std::string full = dirPath + "/" + name;
        struct stat st;
        if (stat(full.c_str(), &st) == 0) {
            e.isDir = S_ISDIR(st.st_mode);
            e.size  = st.st_size;
            e.mtime = st.st_mtime;
        } else {
            e.isDir = false;
            e.size  = 0;
            e.mtime = 0;
        }
        entries.push_back(e);
    }
    closedir(dir);
    std::sort(entries.begin(), entries.end(), cmpEntries);

    // Build HTML
    std::ostringstream html;
    html << "<!DOCTYPE html>\r\n"
         << "<html><head>"
         << "<meta charset=\"UTF-8\">"
         << "<title>Index of " << uri << "</title>"
         << "<style>"
         << "body{font-family:monospace;padding:20px;}"
         << "table{border-collapse:collapse;width:100%;}"
         << "th,td{text-align:left;padding:4px 12px;}"
         << "tr:nth-child(even){background:#f2f2f2;}"
         << "a{text-decoration:none;color:#0645ad;}"
         << "a:hover{text-decoration:underline;}"
         << "</style></head><body>\r\n"
         << "<h1>Index of " << uri << "</h1><hr>\r\n"
         << "<table><thead><tr>"
         << "<th>Name</th><th>Last Modified</th><th>Size</th>"
         << "</tr></thead><tbody>\r\n";

    for (size_t i = 0; i < entries.size(); i++) {
        const DirEntry& e = entries[i];
        std::string href = uri;
        if (!href.empty() && href[href.size()-1] != '/') href += '/';
        href += e.name;
        if (e.isDir) href += '/';

        html << "<tr><td><a href=\"" << href << "\">"
             << e.name << (e.isDir ? "/" : "") << "</a></td>"
             << "<td>" << fmtTime(e.mtime) << "</td>"
             << "<td>" << (e.isDir ? "-" : fmtSize(e.size)) << "</td>"
             << "</tr>\r\n";
    }

    html << "</tbody></table><hr><p><em>webserv/1.0</em></p></body></html>\r\n";

    return Response(200, html.str(), "text/html");
}
