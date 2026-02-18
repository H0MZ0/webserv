#ifndef SESSION_HPP
#define SESSION_HPP

#include <string>
#include <map>
#include <ctime>

// Data stored for one session
struct SessionData {
    std::map<std::string, std::string> data;  // arbitrary key-value pairs
    time_t                             lastAccess;
};

class SessionManager {
private:
    static std::map<std::string, SessionData> _sessions;
    static int                                _timeout;  // seconds until expiry

    static std::string _generateId();  // creates unique 32-char hex ID

public:
    // Create a new session — returns the new session ID
    static std::string createSession();

    // Returns true if the session exists AND has not expired
    static bool sessionExists(const std::string& id);

    // Store a key-value pair inside a session
    static void set(const std::string& id,
                    const std::string& key,
                    const std::string& value);

    // Retrieve a value from a session ("" if key or session not found)
    static std::string get(const std::string& id, const std::string& key);

    // Delete a session (e.g. on logout)
    static void destroy(const std::string& id);

    // Remove all sessions whose lastAccess is older than _timeout — call once per request
    static void cleanExpired();

    // Parse the Cookie header string to find a specific cookie by name
    // e.g. parseCookie("session_id=abc; user=john", "session_id") -> "abc"
    static std::string parseCookie(const std::string& cookieHeader,
                                   const std::string& name);

    // Build the value for a Set-Cookie response header
    // e.g. "session_id=abc123; Max-Age=3600; Path=/; HttpOnly"
    static std::string buildSetCookie(const std::string& id);
};

#endif
