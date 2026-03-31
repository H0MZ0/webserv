/* =========================================================================
 *  SAID Unit Test Suite — HttpRequest & HttpResponse
 *  Covers: GET/POST/DELETE basics, chunked body, query-string parsing,
 *          directory-to-slash redirect, MIME types, config redirections,
 *          method restrictions, payload limits, path-traversal, autoindex.
 *  All C++98.  Uses mock Server/Location from config/.
 * ========================================================================= */

#include "HttpRequest.hpp"
#include "HttpResponse.hpp"
#include <iostream>
#include <sstream>
#include <fstream>
#include <cstdio>
#include <cstring>
#include <sys/stat.h>
#include <unistd.h>

/* ── colour helpers (ANSI) ─────────────────────────────────────────────── */
static const char* GREEN = "\033[32m";
static const char* RED   = "\033[31m";
static const char* CYAN  = "\033[36m";
static const char* YELLOW = "\033[33m";
static const char* RESET = "\033[0m";

/* ── counters ──────────────────────────────────────────────────────────── */
static int g_passed = 0;
static int g_failed = 0;

/* ── tiny helpers ──────────────────────────────────────────────────────── */
static void ensureDir(const char* p)
{
    struct stat st;
    if (stat(p, &st) == -1)
        mkdir(p, 0777);
}

static void writeFile(const std::string& p, const std::string& c)
{
    std::ofstream f(p.c_str(), std::ios::out | std::ios::binary);
    f << c;
}

static bool fileExists(const std::string& p)
{
    return access(p.c_str(), F_OK) == 0;
}

static std::string readFileContent(const std::string& p)
{
    std::ifstream f(p.c_str(), std::ios::in | std::ios::binary);
    std::stringstream buf;
    buf << f.rdbuf();
    return buf.str();
}

static int extractStatus(const std::string& resp)
{
    std::istringstream ss(resp);
    std::string ver;
    int code = 0;
    ss >> ver >> code;
    return code;
}

static std::string extractHeader(const std::string& resp, const std::string& key)
{
    std::string search = key + ": ";
    size_t pos = resp.find(search);
    if (pos == std::string::npos)
        return "";
    size_t start = pos + search.length();
    size_t end = resp.find("\r\n", start);
    if (end == std::string::npos)
        end = resp.length();
    return resp.substr(start, end - start);
}

/* ── response display helper ───────────────────────────────────────────── */
static void displayResponse(const std::string& resp, bool showBody = true)
{
    size_t headersEnd = resp.find("\r\n\r\n");
    if (headersEnd == std::string::npos)
        headersEnd = resp.find("\n\n");

    std::string headers = resp.substr(0, headersEnd);
    std::string body = (headersEnd != std::string::npos) 
                       ? resp.substr(headersEnd + 4) 
                       : "";

    // Extract first line (status)
    size_t firstLine = headers.find("\r\n");
    if (firstLine == std::string::npos)
        firstLine = headers.find("\n");

    if (firstLine != std::string::npos)
    {
        std::string statusLine = headers.substr(0, firstLine);
        std::cout << "    " << YELLOW << "STATUS: " << statusLine << RESET << "\n";
    }

    // Show key headers
    std::string contentType = extractHeader(resp, "Content-Type");
    if (!contentType.empty())
        std::cout << "    " << YELLOW << "Content-Type: " << contentType << RESET << "\n";

    std::string contentLength = extractHeader(resp, "Content-Length");
    if (!contentLength.empty())
        std::cout << "    " << YELLOW << "Content-Length: " << contentLength << RESET << "\n";

    std::string location = extractHeader(resp, "Location");
    if (!location.empty())
        std::cout << "    " << YELLOW << "Location: " << location << RESET << "\n";

    // Show body preview if requested
    if (showBody && !body.empty())
    {
        size_t bodyPreviewLen = (body.length() > 100) ? 100 : body.length();
        std::string preview = body.substr(0, bodyPreviewLen);
        // Replace newlines in preview for readability
        for (size_t i = 0; i < preview.length(); ++i)
            if (preview[i] == '\n') preview[i] = ' ';
        std::cout << "    " << YELLOW << "Body Preview: " << preview;
        if (body.length() > 100) std::cout << "...";
        std::cout << RESET << "\n";
    }
}

/* ── single-check assertion ────────────────────────────────────────────── */
static void check(const std::string& title, bool ok, const std::string& detail)
{
    if (ok)
    {
        std::cout << "  " << GREEN << "[✓ PASS]" << RESET << " " << title << "\n";
        g_passed++;
    }
    else
    {
        std::cout << "  " << RED << "[✗ FAIL]" << RESET << " " << title;
        if (!detail.empty())
            std::cout << "  (" << detail << ")";
        std::cout << "\n";
        g_failed++;
    }
}

/* ── build raw HTTP request string ─────────────────────────────────────── */
static std::string makeReq(const std::string& method,
                            const std::string& uri,
                            const std::string& body,
                            bool contentLength,
                            const std::string& extraHeaders = "")
{
    std::stringstream r;
    r << method << " " << uri << " HTTP/1.1\r\n";
    r << "Host: localhost\r\n";
    if (contentLength)
    {
        r << "Content-Length: " << body.length() << "\r\n";
    }
    if (!body.empty() && extraHeaders.empty())
        r << "Content-Type: text/plain\r\n";
    if (!extraHeaders.empty())
        r << extraHeaders;
    r << "\r\n" << body;
    return r.str();
}

/* ── execute: feed raw → Server(mock) → buildResponse ──────────────────── */
static std::string exec(const std::string& raw, Server& srv)
{
    HttpRequest req;
    req.feed(raw);
    HttpResponse res(req, srv);
    return res.buildResponse();
}

static std::string execDefault(const std::string& raw)
{
    Server srv;
    srv.getroot() = "./www";
    srv.getindex().push_back("index.html");
    return exec(raw, srv);
}

/* ── section banner ────────────────────────────────────────────────────── */
static void section(const std::string& name)
{
    std::cout << "\n" << CYAN << "━━━ " << name << " ━━━" << RESET << "\n";
}

/* ===================================================================== */
/*                           T E S T   S U I T E                         */
/* ===================================================================== */

/* ── 1. Basic GET ──────────────────────────────────────────────────────── */
static void testBasicGet()
{
    section("BASIC GET");

    // 200 OK — existing file
    {
        std::cout << "\n  " << CYAN << "▸ Test: GET /test.txt (existing file)" << RESET << "\n";
        std::string resp = execDefault(makeReq("GET", "/test.txt", "", false));
        displayResponse(resp, true);
        check("GET /test.txt → 200", extractStatus(resp) == 200, "");
        check("GET /test.txt body", resp.find("Hello, this is test.txt content!") != std::string::npos, "");
    }
    // 200 OK — index resolution
    {
        std::cout << "\n  " << CYAN << "▸ Test: GET / (index resolution)" << RESET << "\n";
        std::string resp = execDefault(makeReq("GET", "/", "", false));
        displayResponse(resp, true);
        check("GET / → 200 (index.html)", extractStatus(resp) == 200, "");
        // check("GET / body", resp.find("Welcome to 1337 Webserv") != std::string::npos, "");
    }
    // 404
    {
        std::cout << "\n  " << CYAN << "▸ Test: GET /nope.txt (non-existent file)" << RESET << "\n";
        std::string resp = execDefault(makeReq("GET", "/nope.txt", "", false));
        displayResponse(resp, true);
        check("GET /nope.txt → 404", extractStatus(resp) == 404, "");
    }
    // 403 — unreadable file
    {
        std::cout << "\n  " << CYAN << "▸ Test: GET /forbidden.txt (permission denied)" << RESET << "\n";
        writeFile("./www/forbidden.txt", "secret");
        chmod("./www/forbidden.txt", 0);
        std::string resp = execDefault(makeReq("GET", "/forbidden.txt", "", false));
        displayResponse(resp, false);
        check("GET /forbidden.txt → 403", extractStatus(resp) == 403, "");
        chmod("./www/forbidden.txt", 0644);
        std::remove("./www/forbidden.txt");
    }
}

/* ── 2. Basic POST ─────────────────────────────────────────────────────── */
static void testBasicPost()
{
    section("BASIC POST");

    std::remove("./www/uploads/hello.txt");
    std::string body = "The quick brown fox jumps over the lazy dog.";
    
    {
        std::cout << "\n  " << CYAN << "▸ Test: POST /hello.txt (create new file)" << RESET << "\n";
        std::string resp = execDefault(makeReq("POST", "/hello.txt", body, true));
        displayResponse(resp, false);
        check("POST /hello.txt → 201", extractStatus(resp) == 201, "");
        check("POST file created",     fileExists("./www/uploads/hello.txt"), "");
        check("POST file content",     readFileContent("./www/uploads/hello.txt") == body, "");
    }

    // missing Content-Length on POST
    {
        std::cout << "\n  " << CYAN << "▸ Test: POST without Content-Length (bad request)" << RESET << "\n";
        std::string resp = execDefault(makeReq("POST", "/x.txt", "data", false));
        displayResponse(resp, false);
        check("POST no Content-Length → 400", extractStatus(resp) == 400, "");
    }
}

/* ── 3. Basic DELETE ───────────────────────────────────────────────────── */
static void testBasicDelete()
{
    section("BASIC DELETE");

    // successful delete
    {
        std::cout << "\n  " << CYAN << "▸ Test: DELETE /bye.txt (delete file)" << RESET << "\n";
        writeFile("./www/bye.txt", "bye");
        std::string resp = execDefault(makeReq("DELETE", "/bye.txt", "", false));
        displayResponse(resp, false);
        check("DELETE /bye.txt → 204",       extractStatus(resp) == 204, "");
        check("DELETE file removed",         !fileExists("./www/bye.txt"), "");
    }

    // delete non-existent file
    {
        std::cout << "\n  " << CYAN << "▸ Test: DELETE /ghost.txt (file not found)" << RESET << "\n";
        std::string resp = execDefault(makeReq("DELETE", "/ghost.txt", "", false));
        displayResponse(resp, false);
        check("DELETE missing → 404",        extractStatus(resp) == 404, "");
    }

    // delete directory
    {
        std::cout << "\n  " << CYAN << "▸ Test: DELETE /delete_test_dir (directory forbidden)" << RESET << "\n";
        std::string resp = execDefault(makeReq("DELETE", "/delete_test_dir", "", false));
        displayResponse(resp, false);
        check("DELETE directory → 403",      extractStatus(resp) == 403, "");
    }
}

/* ── 4. Chunked Transfer-Encoding ──────────────────────────────────────── */
static void testChunked()
{
    section("CHUNKED TRANSFER-ENCODING");

    // 4a. HttpRequest: single feed — full chunked message at once
    {
        std::cout << "\n  " << CYAN << "▸ Test: Chunked encoding (single feed)" << RESET << "\n";
        std::string raw = "POST /upload.txt HTTP/1.1\r\n"
                          "Host: localhost\r\n"
                          "Transfer-Encoding: chunked\r\n"
                          "\r\n"
                          "5\r\nHello\r\n"
                          "1\r\n \r\n"
                          "6\r\nWorld!\r\n"
                          "0\r\n\r\n";
        HttpRequest req;
        bool done = req.feed(raw);
        std::cout << "    " << YELLOW << "Assembled body: '" << req.getBody() << "'" << RESET << "\n";
        check("Chunked single-feed done",   done, "");
        check("Chunked no error",           !req.hasError(), "");
        check("Chunked body assembled",     req.getBody() == "Hello World!", "got: " + req.getBody());
        check("Chunked contentLength=12",   req.getContentLength() == 12, "");
    }

    // 4b. HttpRequest: incremental feeding (simulates slow network)
    {
        std::cout << "\n  " << CYAN << "▸ Test: Chunked encoding (incremental feed)" << RESET << "\n";
        HttpRequest req;
        req.feed("POST /up HTTP/1.1\r\nHost: localhost\r\n");
        req.feed("Transfer-Encoding: chunked\r\n\r\n");
        req.feed("4\r\nWiki\r\n");
        req.feed("5\r\npedia\r\n");
        bool done = req.feed("0\r\n\r\n");
        std::cout << "    " << YELLOW << "Assembled body: '" << req.getBody() << "'" << RESET << "\n";
        check("Chunked incremental done",   done, "");
        check("Chunked incremental body",   req.getBody() == "Wikipedia", "got: " + req.getBody());
    }

    // 4c. Full round-trip: chunked POST → file created
    {
        std::cout << "\n  " << CYAN << "▸ Test: Chunked POST (round-trip file creation)" << RESET << "\n";
        std::remove("./www/uploads/chunked_up.txt");
        std::string raw = "POST /chunked_up.txt HTTP/1.1\r\n"
                          "Host: localhost\r\n"
                          "Transfer-Encoding: chunked\r\n"
                          "\r\n"
                          "D\r\nChunked data!\r\n"
                          "0\r\n\r\n";
        std::string resp = execDefault(raw);
        displayResponse(resp, false);
        check("Chunked POST → 201",        extractStatus(resp) == 201, "");
        check("Chunked POST file created",  fileExists("./www/uploads/chunked_up.txt"), "");
        check("Chunked POST file content",  readFileContent("./www/uploads/chunked_up.txt") == "Chunked data!", "");
    }

    // 4d. Oversized chunked body → 413
    {
        std::cout << "\n  " << CYAN << "▸ Test: Chunked overflow (exceeds 10MB limit)" << RESET << "\n";
        HttpRequest req;
        std::string header = "POST /big HTTP/1.1\r\nHost: localhost\r\nTransfer-Encoding: chunked\r\n\r\n";
        req.feed(header);
        // Send a single chunk that exceeds MAX_BODY_SIZE (10MB)
        std::stringstream chunkLine;
        chunkLine << std::hex << (10485761);
        std::string huge = chunkLine.str() + "\r\n" + std::string(10485761, 'X') + "\r\n0\r\n\r\n";
        req.feed(huge);
        std::cout << "    " << YELLOW << "Error status: " << req.getStatusCode() << RESET << "\n";
        check("Chunked overflow → error",   req.hasError(), "");
        check("Chunked overflow → 413",     req.getStatusCode() == 413, "");
    }

    // 4e. Malformed chunk size (non-hex) → 400
    {
        std::cout << "\n  " << CYAN << "▸ Test: Malformed chunk size (invalid hex)" << RESET << "\n";
        std::string raw = "POST /x HTTP/1.1\r\n"
                          "Host: localhost\r\n"
                          "Transfer-Encoding: chunked\r\n"
                          "\r\n"
                          "gggg\r\ndata\r\n"
                          "0\r\n\r\n";
        HttpRequest req;
        req.feed(raw);
        std::cout << "    " << YELLOW << "Error status: " << req.getStatusCode() << RESET << "\n";
        check("Malformed chunk hex → error", req.hasError(), "");
        check("Malformed chunk hex → 400",   req.getStatusCode() == 400, "");
    }

    // 4f. Empty chunk size line → 400
    {
        std::cout << "\n  " << CYAN << "▸ Test: Empty chunk size line (bad format)" << RESET << "\n";
        std::string raw = "POST /x HTTP/1.1\r\n"
                          "Host: localhost\r\n"
                          "Transfer-Encoding: chunked\r\n"
                          "\r\n"
                          "\r\ndata\r\n"
                          "0\r\n\r\n";
        HttpRequest req;
        req.feed(raw);
        std::cout << "    " << YELLOW << "Error status: " << req.getStatusCode() << RESET << "\n";
        check("Empty chunk size → error",   req.hasError(), "");
        check("Empty chunk size → 400",     req.getStatusCode() == 400, "");
    }
}

/* ── 5. Query String Parsing ───────────────────────────────────────────── */
static void testQueryString()
{
    section("QUERY STRING PARSING");

    // 5a. HttpRequest level: path vs queryString
    {
        std::cout << "\n  " << CYAN << "▸ Test: Parse query string from URI" << RESET << "\n";
        HttpRequest req;
        req.feed("GET /test.txt?user=said&lang=en HTTP/1.1\r\nHost: localhost\r\n\r\n");
        std::cout << "    " << YELLOW << "Path: " << req.getPath() << RESET << "\n";
        std::cout << "    " << YELLOW << "Query: " << req.getQueryString() << RESET << "\n";
        check("QS path = /test.txt",        req.getPath() == "/test.txt", "got: " + req.getPath());
        check("QS queryString",             req.getQueryString() == "user=said&lang=en",
              "got: " + req.getQueryString());
        check("QS full uri preserved",      req.getUri() == "/test.txt?user=said&lang=en",
              "got: " + req.getUri());
    }

    // 5b. No query string
    {
        std::cout << "\n  " << CYAN << "▸ Test: URI without query string" << RESET << "\n";
        HttpRequest req;
        req.feed("GET /test.txt HTTP/1.1\r\nHost: localhost\r\n\r\n");
        std::cout << "    " << YELLOW << "Path: " << req.getPath() << RESET << "\n";
        check("No QS: path = /test.txt",    req.getPath() == "/test.txt", "");
        check("No QS: queryString empty",   req.getQueryString().empty(), "");
    }

    // 5c. Response still resolves the file (stat ignores ?...)
    {
        std::cout << "\n  " << CYAN << "▸ Test: GET with query string (resolves file)" << RESET << "\n";
        std::string resp = execDefault(makeReq("GET", "/test.txt?user=said", "", false));
        displayResponse(resp, true);
        check("GET /test.txt?... → 200",    extractStatus(resp) == 200, "");
        check("GET /test.txt?... body ok",   resp.find("Hello, this is test.txt content!") != std::string::npos, "");
    }

    // 5d. Query on non-existent file → still 404
    {
        std::cout << "\n  " << CYAN << "▸ Test: Query on non-existent file" << RESET << "\n";
        std::string resp = execDefault(makeReq("GET", "/nope?x=1", "", false));
        displayResponse(resp, false);
        check("GET /nope?x=1 → 404",        extractStatus(resp) == 404, "");
    }
}

/* ── 6. Directory-to-Slash Redirect ────────────────────────────────────── */
static void testDirRedirect()
{
    section("DIRECTORY-TO-SLASH REDIRECT");

    // /docs is a directory → should redirect to /docs/
    {
        std::cout << "\n  " << CYAN << "▸ Test: Redirect /docs to /docs/" << RESET << "\n";
        std::string resp = execDefault(makeReq("GET", "/docs", "", false));
        displayResponse(resp, false);
        check("GET /docs → 301",            extractStatus(resp) == 301, "");
        std::string loc = extractHeader(resp, "Location");
        std::cout << "    " << YELLOW << "Redirect location: " << loc << RESET << "\n";
        check("Location: /docs/",           loc == "/docs/", "got: " + loc);
    }

    // /docs/ (with slash) → should NOT redirect (tries index, autoindex, or 403)
    {
        std::cout << "\n  " << CYAN << "▸ Test: GET /docs/ (no redirect needed)" << RESET << "\n";
        std::string resp = execDefault(makeReq("GET", "/docs/", "", false));
        displayResponse(resp, false);
        int st = extractStatus(resp);
        check("GET /docs/ → not 301",       st != 301, "");
    }

    // directory redirect preserves query-string
    {
        std::cout << "\n  " << CYAN << "▸ Test: Redirect preserves query string" << RESET << "\n";
        std::string resp = execDefault(makeReq("GET", "/docs?page=1", "", false));
        displayResponse(resp, false);
        check("GET /docs?page=1 → 301",     extractStatus(resp) == 301, "");
        std::string loc = extractHeader(resp, "Location");
        std::cout << "    " << YELLOW << "Redirect with query: " << loc << RESET << "\n";
        check("Location: /docs/?page=1",    loc == "/docs/?page=1", "got: " + loc);
    }

    // /uploads is a directory
    {
        std::cout << "\n  " << CYAN << "▸ Test: Redirect /uploads to /uploads/" << RESET << "\n";
        std::string resp = execDefault(makeReq("GET", "/uploads", "", false));
        displayResponse(resp, false);
        check("GET /uploads → 301",         extractStatus(resp) == 301, "");
    }
}

/* ── 7. MIME Types ─────────────────────────────────────────────────────── */
static void testMimeTypes()
{
    section("MIME TYPES");

    struct MimeTest { const char* ext; const char* expected; };
    MimeTest tests[] = {
        {"html",  "text/html"},
        {"css",   "text/css"},
        {"js",    "application/javascript"},
        {"jpg",   "image/jpeg"},
        {"jpeg",  "image/jpeg"},
        {"png",   "image/png"},
        {"gif",   "image/gif"},
        {"svg",   "image/svg+xml"},
        {"ico",   "image/x-icon"},
        {"json",  "application/json"},
        {"xml",   "application/xml"},
        {"pdf",   "application/pdf"},
        {"mp4",   "video/mp4"},
        {"txt",   "text/plain"}
    };
    size_t count = sizeof(tests) / sizeof(tests[0]);

    std::cout << "\n  " << CYAN << "▸ Testing MIME type detection for various file extensions" << RESET << "\n";
    for (size_t i = 0; i < count; ++i)
    {
        std::string filename = std::string("testfile.") + tests[i].ext;
        writeFile(std::string("./www/") + filename, "data");

        std::string resp = execDefault(makeReq("GET", "/" + filename, "", false));
        std::string ct = extractHeader(resp, "Content-Type");

        std::string label = std::string(".") + tests[i].ext + " → " + tests[i].expected;
        if (i == 0) std::cout << "    " << YELLOW << "Results:" << RESET << "\n";
        if (ct == tests[i].expected)
            std::cout << "    " << GREEN << "✓" << RESET << " " << label << "\n";
        else
            std::cout << "    " << RED << "✗" << RESET << " " << label << " (got: " << ct << ")\n";
        
        check(label, ct == tests[i].expected, "got: " + ct);

        std::remove((std::string("./www/") + filename).c_str());
    }

    // unknown extension → application/octet-stream
    {
        std::cout << "\n  " << CYAN << "▸ Test: Unknown extension (.xyz)" << RESET << "\n";
        writeFile("./www/testfile.xyz", "data");
        std::string resp = execDefault(makeReq("GET", "/testfile.xyz", "", false));
        std::string ct = extractHeader(resp, "Content-Type");
        std::cout << "    " << YELLOW << "Content-Type: " << ct << RESET << "\n";
        check(".xyz → octet-stream",        ct == "application/octet-stream", "got: " + ct);
        std::remove("./www/testfile.xyz");
    }
}

/* ── 8. Config Redirection (return directive) ──────────────────────────── */
static void testConfigRedirection()
{
    section("CONFIG REDIRECTION (return directive)");

    Server srv;
    srv.getroot() = "./www";
    srv.getindex().push_back("index.html");

    // location /old → 301 https://example.com/new
    Location loc;
    loc.getpath() = "/old";
    loc.getredirection() = std::make_pair(301, std::string("https://example.com/new"));
    srv.getlocation().push_back(loc);

    // 302 temporary redirect
    Location loc2;
    loc2.getpath() = "/tmp";
    loc2.getredirection() = std::make_pair(302, std::string("/other"));
    srv.getlocation().push_back(loc2);

    {
        std::cout << "\n  " << CYAN << "▸ Test: Permanent redirect (301)" << RESET << "\n";
        std::string resp = exec(makeReq("GET", "/old", "", false), srv);
        displayResponse(resp, false);
        check("Redir /old → 301",           extractStatus(resp) == 301, "");
        std::string loc_h = extractHeader(resp, "Location");
        std::cout << "    " << YELLOW << "Redirect target: " << loc_h << RESET << "\n";
        check("Redir Location header",      loc_h == "https://example.com/new", "got: " + loc_h);
        check("Redir body empty",           resp.find("\r\n\r\n") == resp.length() - 4
                                             || resp.substr(resp.find("\r\n\r\n") + 4).empty(), "");
    }
    {
        std::cout << "\n  " << CYAN << "▸ Test: Temporary redirect (302)" << RESET << "\n";
        std::string resp = exec(makeReq("GET", "/tmp", "", false), srv);
        displayResponse(resp, false);
        check("Redir /tmp → 302",           extractStatus(resp) == 302, "");
        std::string loc_h = extractHeader(resp, "Location");
        std::cout << "    " << YELLOW << "Redirect target: " << loc_h << RESET << "\n";
        check("Redir /tmp Location",        loc_h == "/other", "");
    }
}

/* ── 9. Method Restriction via Location ────────────────────────────────── */
static void testMethodRestriction()
{
    section("METHOD RESTRICTION");

    Server srv;
    srv.getroot() = "./www";
    srv.getindex().push_back("index.html");

    Location loc;
    loc.getpath() = "/";
    loc.getallowmethods().push_back("GET");
    srv.getlocation().push_back(loc);

    {
        std::cout << "\n  " << CYAN << "▸ Test: GET allowed" << RESET << "\n";
        std::string resp = exec(makeReq("GET", "/test.txt", "", false), srv);
        displayResponse(resp, true);
        check("GET allowed → 200",          extractStatus(resp) == 200, "");
    }
    {
        std::cout << "\n  " << CYAN << "▸ Test: DELETE blocked (not in allow list)" << RESET << "\n";
        std::string resp = exec(makeReq("DELETE", "/test.txt", "", false), srv);
        displayResponse(resp, false);
        check("DELETE blocked → 405",       extractStatus(resp) == 405, "");
    }
    {
        std::cout << "\n  " << CYAN << "▸ Test: POST blocked (not in allow list)" << RESET << "\n";
        std::string body = "data";
        std::string resp = exec(makeReq("POST", "/x.txt", body, true), srv);
        displayResponse(resp, false);
        check("POST blocked → 405",         extractStatus(resp) == 405, "");
    }
}

/* ── 10. Autoindex ─────────────────────────────────────────────────────── */
static void testAutoindex()
{
    section("AUTOINDEX");

    {
        std::cout << "\n  " << CYAN << "▸ Test: Autoindex directory listing" << RESET << "\n";
        Server srv;
        srv.getroot() = "./www";

        Location loc;
        loc.getpath() = "/docs";
        loc.getautoindex() = true;
        srv.getlocation().push_back(loc);

        writeFile("./www/docs/info.txt", "information");

        std::string resp = exec(makeReq("GET", "/docs/", "", false), srv);
        displayResponse(resp, true);
        check("Autoindex → 200",                extractStatus(resp) == 200, "");
        check("Autoindex lists info.txt",        resp.find("info.txt") != std::string::npos, "");
        check("Autoindex has Index of",          resp.find("Index of") != std::string::npos, "");
    }

    // Without autoindex, same dir → 403
    {
        std::cout << "\n  " << CYAN << "▸ Test: Disabled autoindex (forbidden)" << RESET << "\n";
        Server srv2;
        srv2.getroot() = "./www";

        std::string resp2 = exec(makeReq("GET", "/docs/", "", false), srv2);
        displayResponse(resp2, false);
        check("No autoindex → 403",         extractStatus(resp2) == 403, "");
    }
}

/* ── 11. Payload Limits ────────────────────────────────────────────────── */
static void testPayloadLimits()
{
    section("PAYLOAD LIMITS");

    std::remove("./www/uploads/large.txt");
    std::remove("./www/uploads/toobig.txt");

    // within limit
    {
        std::cout << "\n  " << CYAN << "▸ Test: 1MB file upload (within limit)" << RESET << "\n";
        std::string big(1000000, 'A');
        std::string resp = execDefault(makeReq("POST", "/large.txt", big, true));
        displayResponse(resp, false);
        size_t fileSize = readFileContent("./www/uploads/large.txt").size();
        std::cout << "    " << YELLOW << "File size: " << fileSize << " bytes" << RESET << "\n";
        check("1MB POST → 201",             extractStatus(resp) == 201, "");
        check("1MB file size ok",            fileSize == 1000000, "");
    }

    // exceed MAX_BODY_SIZE (10MB) at request-parser level
    {
        std::cout << "\n  " << CYAN << "▸ Test: 10MB+ file upload (exceeds limit)" << RESET << "\n";
        std::string huge(10485761, 'B');
        std::string resp = execDefault(makeReq("POST", "/toobig.txt", huge, true));
        displayResponse(resp, false);
        check("10MB+ POST → 413",           extractStatus(resp) == 413, "");
        check("Oversized file not created",  !fileExists("./www/uploads/toobig.txt"), "");
    }

    // exceed server max_body (custom limit of 100 bytes)
    {
        std::cout << "\n  " << CYAN << "▸ Test: Exceed server custom maxBody (100 bytes)" << RESET << "\n";
        std::remove("./www/uploads/srvlimit.txt");
        Server srv;
        srv.getroot() = "./www";
        srv.getindex().push_back("index.html");
        srv.getmaxBody() = 100;

        std::string body(200, 'C');
        std::string resp = exec(makeReq("POST", "/srvlimit.txt", body, true), srv);
        displayResponse(resp, false);
        std::cout << "    " << YELLOW << "Body size: " << body.length() << ", Limit: 100" << RESET << "\n";
        check("Server maxBody 100 → 413",   extractStatus(resp) == 413, "");
    }
}

/* ── 12. Path Traversal ────────────────────────────────────────────────── */
static void testPathTraversal()
{
    section("PATH TRAVERSAL SECURITY");

    std::string resp;
    
    {
        std::cout << "\n  " << CYAN << "▸ Test: Path traversal with /../" << RESET << "\n";
        resp = execDefault(makeReq("GET", "/../../etc/passwd", "", false));
        displayResponse(resp, false);
        check("/../ traversal → 400",            extractStatus(resp) == 400, "");
    }

    {
        std::cout << "\n  " << CYAN << "▸ Test: Encoded path traversal (%2e%2e)" << RESET << "\n";
        resp = execDefault(makeReq("GET", "/%2e%2e/%2e%2e/etc/passwd", "", false));
        displayResponse(resp, false);
        check("%2e%2e encoded traversal → 400",  extractStatus(resp) == 400, "");
    }

    {
        std::cout << "\n  " << CYAN << "▸ Test: DELETE with path traversal" << RESET << "\n";
        resp = execDefault(makeReq("DELETE", "/../../Makefile", "", false));
        displayResponse(resp, false);
        check("DELETE traversal → 400",          extractStatus(resp) == 400, "");
    }
}

/* ── 13. Malformed Requests ────────────────────────────────────────────── */
static void testMalformedRequests()
{
    section("MALFORMED REQUESTS");

    // no host in HTTP/1.1
    {
        std::cout << "\n  " << CYAN << "▸ Test: Missing Host header (required in HTTP/1.1)" << RESET << "\n";
        std::string raw = "GET /test.txt HTTP/1.1\r\n\r\n";
        std::string resp = execDefault(raw);
        displayResponse(resp, false);
        check("Missing Host → 400",         extractStatus(resp) == 400, "");
    }
    // bad HTTP version
    {
        std::cout << "\n  " << CYAN << "▸ Test: Unsupported HTTP version (2.0)" << RESET << "\n";
        std::string raw = "GET / HTTP/2.0\r\nHost: x\r\n\r\n";
        std::string resp = execDefault(raw);
        displayResponse(resp, false);
        check("HTTP/2.0 → 400",             extractStatus(resp) == 400, "");
    }
    // unsupported method
    {
        std::cout << "\n  " << CYAN << "▸ Test: Unsupported method (PUT)" << RESET << "\n";
        std::string raw = "PUT /x HTTP/1.1\r\nHost: x\r\nContent-Length: 0\r\n\r\n";
        std::string resp = execDefault(raw);
        displayResponse(resp, false);
        check("PUT → 501",                  extractStatus(resp) == 501, "");
    }
    // extra tokens on request line
    {
        std::cout << "\n  " << CYAN << "▸ Test: Extra tokens in request line" << RESET << "\n";
        std::string raw = "GET / HTTP/1.1 extra\r\nHost: x\r\n\r\n";
        std::string resp = execDefault(raw);
        displayResponse(resp, false);
        check("Extra token in request line → 400", extractStatus(resp) == 400, "");
    }
    // HTTP/1.0 without Host (should be fine)
    {
        std::cout << "\n  " << CYAN << "▸ Test: HTTP/1.0 without Host (allowed)" << RESET << "\n";
        std::string raw = "GET /test.txt HTTP/1.0\r\n\r\n";
        std::string resp = execDefault(raw);
        displayResponse(resp, true);
        check("HTTP/1.0 no Host → 200",     extractStatus(resp) == 200, "");
    }
}

/* ── 14. Upload Store Location ─────────────────────────────────────────── */
static void testUploadStore()
{
    section("UPLOAD STORE (Location)");

    ensureDir("./www/custom_uploads");
    std::remove("./www/custom_uploads/stored.txt");

    {
        std::cout << "\n  " << CYAN << "▸ Test: Custom upload_store directory" << RESET << "\n";
        Server srv;
        srv.getroot() = "./www";
        srv.getindex().push_back("index.html");

        Location loc;
        loc.getpath() = "/";
        loc.getuploadstore() = "./www/custom_uploads";
        srv.getlocation().push_back(loc);

        std::string body = "stored via custom upload_store";
        std::string resp = exec(makeReq("POST", "/stored.txt", body, true), srv);
        displayResponse(resp, false);
        std::cout << "    " << YELLOW << "Upload store path: ./www/custom_uploads" << RESET << "\n";
        check("Custom upload_store → 201",      extractStatus(resp) == 201, "");
        check("File in custom dir",             fileExists("./www/custom_uploads/stored.txt"), "");
        check("File content matches",           readFileContent("./www/custom_uploads/stored.txt") == body, "");
        std::cout << "    " << YELLOW << "File content verified: " << readFileContent("./www/custom_uploads/stored.txt") << RESET << "\n";
    }

    std::remove("./www/custom_uploads/stored.txt");
}

/* ===================================================================== */
/*                              M A I N                                  */
/* ===================================================================== */

int main()
{
    // prepare fixture dirs
    ensureDir("./www");
    ensureDir("./www/uploads");
    ensureDir("./www/delete_test_dir");
    ensureDir("./www/docs");
    writeFile("./www/docs/info.txt", "information");

    std::cout << CYAN
              << "\n╔═══════════════════════════════════════════════╗\n"
              <<   "║    SAID — HttpRequest / HttpResponse Tests    ║\n"
              <<   "╚═══════════════════════════════════════════════╝\n"
              << RESET;

    testBasicGet();
    testBasicPost();
    testBasicDelete();
    testChunked();
    testQueryString();
    testDirRedirect();
    testMimeTypes();
    testConfigRedirection();
    testMethodRestriction();
    testAutoindex();
    testPayloadLimits();
    testPathTraversal();
    testMalformedRequests();
    testUploadStore();

    std::cout << "\n" << CYAN << "━━━ SUMMARY ━━━" << RESET << "\n";
    std::cout << "  Total : " << (g_passed + g_failed) << "\n";
    std::cout << "  " << GREEN << "Passed: " << g_passed << RESET << "\n";
    std::cout << "  " << RED   << "Failed: " << g_failed << RESET << "\n\n";

    // cleanup temp files
    std::remove("./www/uploads/hello.txt");
    std::remove("./www/uploads/chunked_up.txt");
    std::remove("./www/uploads/large.txt");

    return g_failed == 0 ? 0 : 1;
}