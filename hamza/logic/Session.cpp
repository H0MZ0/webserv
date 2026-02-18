#include "../include/Session.hpp"
#include <sstream>
#include <cstdlib>
#include <unistd.h>   // getpid()

// ---------------------------------------------------------------------------
// Static member definitions — required exactly once in a .cpp file
// ---------------------------------------------------------------------------
std::map<std::string, SessionData> SessionManager::_sessions;
int                                 SessionManager::_timeout = 3600;

// ---------------------------------------------------------------------------
// _generateId — unique 32-char hex string
// ---------------------------------------------------------------------------
std::string SessionManager::_generateId() {
    static int counter = 0;
    ++counter;

    // Combine several entropy sources
    unsigned long a = static_cast<unsigned long>(time(NULL));
    unsigned long b = static_cast<unsigned long>(getpid());
    unsigned long c = static_cast<unsigned long>(rand());   // srand() by caller
    unsigned long d = static_cast<unsigned long>(counter);

    // Simple mix: XOR + rotate
    unsigned long h1 = (a ^ (b << 16) ^ (c >> 8) ^ d);
    unsigned long h2 = (b ^ (c << 8)  ^ (a >> 4) ^ (d * 2654435761UL));

    // Format as 32-char hex string
    std::ostringstream oss;
    oss << std::hex;
    // Pad each half to 16 hex chars
    for (int shift = 60; shift >= 0; shift -= 4)
        oss << ((h1 >> shift) & 0xF);
    for (int shift = 60; shift >= 0; shift -= 4)
        oss << ((h2 >> shift) & 0xF);
    return oss.str();
}

// ---------------------------------------------------------------------------
// createSession — make a new empty session, return its ID
// ---------------------------------------------------------------------------
std::string SessionManager::createSession() {
    std::string id = _generateId();
    // Ensure ID is truly unique (extremely rare collision)
    while (_sessions.count(id))
        id = _generateId();

    SessionData sd;
    sd.lastAccess = time(NULL);
    _sessions[id] = sd;
    return id;
}

// ---------------------------------------------------------------------------
// sessionExists — true only if session exists AND is not expired
// ---------------------------------------------------------------------------
bool SessionManager::sessionExists(const std::string& id) {
    std::map<std::string, SessionData>::iterator it = _sessions.find(id);
    if (it == _sessions.end())
        return false;
    if (time(NULL) - it->second.lastAccess > _timeout) {
        _sessions.erase(it);
        return false;
    }
    return true;
}

// ---------------------------------------------------------------------------
// set — store key=value inside a session and refresh its timestamp
// ---------------------------------------------------------------------------
void SessionManager::set(const std::string& id,
                         const std::string& key,
                         const std::string& value) {
    if (!sessionExists(id))
        return;
    _sessions[id].data[key]    = value;
    _sessions[id].lastAccess   = time(NULL);
}

// ---------------------------------------------------------------------------
// get — read a value from a session, returns "" if not found
// ---------------------------------------------------------------------------
std::string SessionManager::get(const std::string& id, const std::string& key) {
    if (!sessionExists(id))
        return "";
    _sessions[id].lastAccess = time(NULL);  // refresh on read too
    std::map<std::string, std::string>::const_iterator it =
        _sessions[id].data.find(key);
    if (it == _sessions[id].data.end())
        return "";
    return it->second;
}

// ---------------------------------------------------------------------------
// destroy — delete a session (logout)
// ---------------------------------------------------------------------------
void SessionManager::destroy(const std::string& id) {
    _sessions.erase(id);
}

// ---------------------------------------------------------------------------
// cleanExpired — remove sessions idle longer than _timeout
//               Call once per incoming request to prevent unbounded growth
// ---------------------------------------------------------------------------
void SessionManager::cleanExpired() {
    time_t now = time(NULL);
    std::map<std::string, SessionData>::iterator it = _sessions.begin();
    while (it != _sessions.end()) {
        if (now - it->second.lastAccess > _timeout) {
            // C++98: erase() returns void, so advance before erasing
            std::map<std::string, SessionData>::iterator toErase = it;
            ++it;
            _sessions.erase(toErase);
        } else {
            ++it;
        }
    }
}

// ---------------------------------------------------------------------------
// parseCookie — find a specific cookie in the Cookie header value
// Input:  "session_id=abc123; user=john; theme=dark"
// Output: "abc123"  (for name="session_id")
// ---------------------------------------------------------------------------
std::string SessionManager::parseCookie(const std::string& cookieHeader,
                                        const std::string& name) {
    size_t pos = 0;
    while (pos < cookieHeader.size()) {
        // Find end of this cookie token
        size_t semi = cookieHeader.find(';', pos);
        if (semi == std::string::npos)
            semi = cookieHeader.size();

        std::string token = cookieHeader.substr(pos, semi - pos);

        // Trim leading whitespace
        size_t start = token.find_first_not_of(" \t");
        if (start != std::string::npos)
            token = token.substr(start);

        // Split on first '='
        size_t eq = token.find('=');
        if (eq != std::string::npos) {
            std::string cookieName  = token.substr(0, eq);
            std::string cookieValue = token.substr(eq + 1);
            if (cookieName == name)
                return cookieValue;
        }
        pos = semi + 1;
    }
    return "";
}

// ---------------------------------------------------------------------------
// buildSetCookie — produce the value for a Set-Cookie response header
// Output: "session_id=abc123; Max-Age=3600; Path=/; HttpOnly"
// ---------------------------------------------------------------------------
std::string SessionManager::buildSetCookie(const std::string& id) {
    std::ostringstream oss;
    oss << "session_id=" << id
        << "; Max-Age=" << _timeout
        << "; Path=/"
        << "; HttpOnly";
    return oss.str();
}
