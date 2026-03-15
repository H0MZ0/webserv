#include "HttpRequest.hpp"
#include "HttpResponse.hpp"
#include <iostream>
#include <vector>
#include <sstream>
#include <fstream>
#include <sys/stat.h>
#include <unistd.h>

static void runCase(const std::string& title, const std::string& raw)
{
    HttpRequest req;
    req.feed(raw);
    Server dummy_server;
    dummy_server.getroot() = "./www";
    HttpResponse res(req, dummy_server);
    std::string final_response = res.buildResponse();

    std::cout << "\n" << title << "\n---------------------------------------\n";
    std::cout << final_response << "\n";
    std::cout << "=======================================\n";
}

static void ensureDir(const char* path)
{
    struct stat st;
    if (stat(path, &st) == -1)
        mkdir(path, 0777);
}

static void writeFile(const std::string& path, const std::string& content)
{
    std::ofstream f(path.c_str(), std::ios::out | std::ios::binary);
    f << content;
}

int main() {
    // Ensure basic folders exist for tests
    ensureDir("./www");
    ensureDir("./www/uploads");
    ensureDir("./www/delete_test_dir");

    // ---------------- GET TESTS (existing style) ----------------
    std::string test_uris[] = {
        "/test.txt",
        "/",
        "/waloo.txt",
        "/forbidden.txt"
    };

    std::cout << "=======================================\n";
    std::cout << "       STARTING GET METHOD TESTS       \n";
    std::cout << "=======================================\n";

    for (int i = 0; i < 4; ++i) {
        std::string raw_request = "GET " + test_uris[i] + " HTTP/1.1\r\nHost: localhost\r\n\r\n";
        runCase(std::string("[GET TEST ") + char('1' + i) + "]: URI " + test_uris[i], raw_request);
    }

    // ---------------- POST TESTS (existing style) ----------------
    std::cout << "\n\n=======================================\n";
    std::cout << "       STARTING POST METHOD TESTS      \n";
    std::cout << "=======================================\n";

    std::string post_uris[] = { "/upload_test.txt", "/new_data.txt" };
    std::string post_bodies[] = {
        "This is a test content for upload.",
        "Another file content for testing POST."
    };

    for (int i = 0; i < 2; ++i) {
        std::stringstream ss;
        ss << post_bodies[i].length();
        std::string content_len = ss.str();

        std::string raw_request =
            "POST " + post_uris[i] + " HTTP/1.1\r\n"
            "Host: localhost\r\n"
            "Content-Length: " + content_len + "\r\n"
            "Content-Type: text/plain\r\n\r\n" +
            post_bodies[i];

        runCase(std::string("[POST TEST ") + char('1' + i) + "]: URI " + post_uris[i], raw_request);
    }
// ---------------- DELETE TESTS ----------------
    std::cout << "\n\n=======================================\n";
    std::cout << "      STARTING DELETE METHOD TESTS     \n";
    std::cout << "=======================================\n";

    writeFile("./www/to_delete.txt", "This file is temporary and will be deleted.");
    runCase("[DELETE TEST 1]: Success (204)", 
            "DELETE /to_delete.txt HTTP/1.1\r\nHost: localhost\r\n\r\n");

    runCase("[DELETE TEST 2]: Not Found (404)", 
            "DELETE /non_existent.txt HTTP/1.1\r\nHost: localhost\r\n\r\n");

    runCase("[DELETE TEST 3]: Forbidden - Directory (403)", 
            "DELETE /delete_test_dir HTTP/1.1\r\nHost: localhost\r\n\r\n");


    runCase("[DELETE TEST 4]: Security Check (403/400)", 
            "DELETE /../../HttpRequest.hpp HTTP/1.1\r\nHost: localhost\r\n\r\n");

    writeFile("./www/script.py", "print('hello')");
    runCase("[DELETE TEST 5]: Delete a CGI script (204)", 
            "DELETE /said HTTP/1.1\r\nHost: localhost\r\n\r\n");

    std::cout << "\n\n=======================================\n";
    std::cout << "       FINAL TEST: LARGE POST (1MB)    \n";
    std::cout << "=======================================\n";

    std::string large_body(1000000, 'A'); 
    std::stringstream ss_large;
    ss_large << large_body.length();
    
    std::string large_request = 
        "POST /large_file.txt HTTP/1.1\r\n"
        "Host: localhost\r\n"
        "Content-Length: " + ss_large.str() + "\r\n"
        "Content-Type: text/plain\r\n\r\n" +
        large_body;

    runCase("[LARGE POST TEST]: Creating 1MB file", large_request);

    struct stat st;
    if (stat("./www/uploads/large_file.txt", &st) == 0) {
        std::cout << "\n[VERIFICATION]: File exists on disk.\n";
        std::cout << "[VERIFICATION]: File size: " << st.st_size << " bytes.\n";
        if (st.st_size == 1000000)
            std::cout << "[RESULT]: SUCCESS - Sizes match perfectly!\n";
        else
            std::cout << "[RESULT]: FAILURE - Sizes don't match!\n";
    } else {
        std::cout << "[RESULT]: FAILURE - File was not created on disk!\n";
    }

    return 0;
}