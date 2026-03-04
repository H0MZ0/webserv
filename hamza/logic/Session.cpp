#include "../include/Session.hpp"
#include <cstdlib>
#include <cstdio>
#include <sstream>
#include <ctime>

// ─── Session ID generation ───────────────────────────────────────────────────

// Build a pseudo-random hex session ID (32 chars).
// C++98 compatible — no <random>.
static std::string generateId() {
    static bool seeded = false;
    if (!seeded) { std::srand((unsigned)std::time(NULL)); seeded = true; }

    std::ostringstream oss;
    for (int i = 0; i < 8; i++) {
        unsigned int val = (unsigned int)std::rand();
        char buf[9];
        sprintf(buf, "%08x", val);
        oss << buf;
    }
    return oss.str();
}

// ─── Public API ─────────────────────────────────────────────────────────────

// Look for an existing session cookie in the request.
// If none found or expired, create a new session.
// Returns the session ID.
std::string Session::startSession(const Request& req) {
    // Default lifetime if not set
    if (_lifetime == 0) _lifetime = 3600;

    // Check for incoming session cookie
    std::string cookieHeader = req.getHeader("cookie");
    if (!cookieHeader.empty()) {
        size_t pos = cookieHeader.find("SESSID=");
        if (pos != std::string::npos) {
            pos += 7;
            size_t end = cookieHeader.find(';', pos);
            std::string id = (end == std::string::npos)
                             ? cookieHeader.substr(pos)
                             : cookieHeader.substr(pos, end - pos);
            if (exists(id))
                return id;
        }
    }

    // New session
    std::string id = generateId();
    _sessions[id];   // empty map
    _expiry[id] = std::time(NULL) + _lifetime;
    return id;
}

void Session::set(const std::string& id, const std::string& key, const std::string& val) {
    _sessions[id][key] = val;
    _expiry[id] = std::time(NULL) + _lifetime;   // refresh
}

std::string Session::get(const std::string& id, const std::string& key) const {
    std::map<std::string, std::map<std::string,std::string> >::const_iterator it =
        _sessions.find(id);
    if (it == _sessions.end()) return "";
    std::map<std::string,std::string>::const_iterator jt = it->second.find(key);
    return jt != it->second.end() ? jt->second : "";
}

void Session::destroy(const std::string& id) {
    _sessions.erase(id);
    _expiry.erase(id);
}

bool Session::exists(const std::string& id) const {
    std::map<std::string, time_t>::const_iterator it = _expiry.find(id);
    if (it == _expiry.end()) return false;
    return std::time(NULL) < it->second;
}

void Session::cleanup() {
    time_t now = std::time(NULL);
    std::map<std::string, time_t>::iterator it = _expiry.begin();
    while (it != _expiry.end()) {
        if (now >= it->second) {
            _sessions.erase(it->first);
            _expiry.erase(it++);
        } else {
            ++it;
        }
    }
}
