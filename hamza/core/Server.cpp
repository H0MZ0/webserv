#include "../include/Server.hpp"

// Longest-prefix match against _locations.
// If URI is "/images/logo.png", a location with path "/images/" wins over "/"
// Falls back to the default "/" location if one exists, otherwise returns a
// default-constructed Location (getRoot() = "/var/www/html").
Location Server::getMatchingLocation(const std::string& uri) const {
    const Location* best = NULL;
    size_t          bestLen = 0;

    for (size_t i = 0; i < _locations.size(); i++) {
        const std::string& lpath = _locations[i].getPath();
        // Check if lpath is a prefix of uri
        if (uri.compare(0, lpath.size(), lpath) == 0) {
            if (lpath.size() > bestLen) {
                bestLen = lpath.size();
                best    = &_locations[i];
            }
        }
    }

    if (best)
        return *best;

    // No location matched — return a default with the server's root
    Location def;
    def.setRoot(_root);
    for (size_t i = 0; i < _indexFiles.size(); i++)
        def.addIndexFile(_indexFiles[i]);
    return def;
}
