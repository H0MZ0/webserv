#ifndef CLIENT_HPP
#define CLIENT_HPP

#include "Request.hpp"
#include <string>

// States of an HTTP/1.1 request parsing pipeline
enum ClientState {
    STATE_READING_HEADERS,
    STATE_READING_BODY,
    STATE_REQUEST_READY,
    STATE_WRITING,
    STATE_DONE
};

class Client {
public:
    int         fd;
    std::string readBuf;       // raw bytes received from socket
    std::string writeBuf;      // bytes waiting to be sent
    Request     request;       // parsed request
    ClientState state;
    bool        shouldClose;   // Connection: close or protocol < 1.1
    bool        headersParsed;
    size_t      contentLength; // expected body size

    Client();
    explicit Client(int fd);
};

#endif
