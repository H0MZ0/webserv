#include "../include/Client.hpp"

Client::Client() : fd(-1), state(STATE_READING_HEADERS),
                   shouldClose(false), headersParsed(false), contentLength(0) {}

Client::Client(int clientFd) : fd(clientFd), state(STATE_READING_HEADERS),
                                shouldClose(false), headersParsed(false), contentLength(0) {}
