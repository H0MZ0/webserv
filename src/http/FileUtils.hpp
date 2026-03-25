#ifndef FILEUTILS_HPP
#define FILEUTILS_HPP

#include <string>
#include <fstream>
#include <sstream>

class FileUtils {
public:

    static bool readFileBinary(const std::string& path, std::string& body, int& statusCode);
    
    static long getFileSize(const std::string& path);
    
    static bool isFileReadable(const std::string& path);
};

#endif
