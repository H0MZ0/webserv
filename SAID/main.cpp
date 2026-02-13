#include "HttpRequest.hpp"
#include "HttpResponse.hpp"
#include <iostream>
#include <vector>

int main() {
    std::string test_uris[] = {
        "/test.txt",      
        "/",                
        "/waloo.txt",     
        "/forbidden.txt"
    };

    std::cout << "=======================================" << std::endl;
    std::cout << "       STARTING GET METHOD TESTS       " << std::endl;
    std::cout << "=======================================" << std::endl;

    for (int i = 0; i < 4; ++i) {
        HttpRequest req;

        std::cout << "\n[TEST " << i + 1 << "]: Requesting URI: " << test_uris[i] << std::endl;
        std::cout << "---------------------------------------" << std::endl;

        std::string raw_request = "GET " + test_uris[i] + " HTTP/1.1\r\nHost: localhost\r\n\r\n";
        req.feed(raw_request);

        HttpResponse res(req);
        
        std::string final_response = res.buildResponse();
        
        if (final_response == "null") {
            std::cout << "Error: buildResponse returned null!" << std::endl;
        } else {
            std::cout << final_response << std::endl;
        }
        std::cout << "=======================================" << std::endl;
    }

    std::cout << "\n\n=======================================" << std::endl;
    std::cout << "       STARTING POST METHOD TESTS      " << std::endl;
    std::cout << "=======================================" << std::endl;

    std::string post_uris[] = {
        "/upload_test.txt",
        "/new_data.txt"
    };

    std::string post_bodies[] = {
        "This is a test content for upload.",
        "Another file content for testing POST."
    };

    for (int i = 0; i < 2; ++i) {
        HttpRequest req;

        std::cout << "\n[TEST " << i + 1 << "]: Posting to URI: " << post_uris[i] << std::endl;
        std::cout << "---------------------------------------" << std::endl;

        std::stringstream ss;
        ss << post_bodies[i].length();
        std::string content_len = ss.str();

        std::string raw_request = "POST " + post_uris[i] + " HTTP/1.1\r\n"
                                  "Host: localhost\r\n"
                                  "Content-Length: " + content_len + "\r\n"
                                  "Content-Type: text/plain\r\n\r\n" + 
                                  post_bodies[i];

        req.feed(raw_request);

        HttpResponse res(req);
        
        std::string final_response = res.buildResponse();
        
        if (final_response == "null") {
            std::cout << "Error: buildResponse returned null!" << std::endl;
        } else {
            std::cout << final_response << std::endl;
        }
        std::cout << "=======================================" << std::endl;
    }

    return 0;
}