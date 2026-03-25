#include "FileUtils.hpp"
#include <unistd.h>
#include <sys/stat.h>

bool FileUtils::readFileBinary(const std::string& path, std::string& body, int& statusCode)
{
    // Check if file exists
    if (access(path.c_str(), F_OK) == -1) {
        statusCode = 404;
        return false;
    }

    // Check if file is readable
    if (access(path.c_str(), R_OK) == -1) {
        statusCode = 403;
        return false;
    }

    // Open file in binary mode
    std::ifstream file(path.c_str(), std::ios::binary);
    if (!file.is_open()) {
        statusCode = 500;
        return false;
    }

    // Get file size
    file.seekg(0, std::ios::end);
    std::streamsize size = file.tellg();
    file.seekg(0, std::ios::beg);

    // Resize body to exact file size
    body.resize(size);

    // Read binary data directly (preserves null bytes and binary content)
    file.read(&body[0], size);

    // Check for read errors
    if (!file) {
        file.close();
        statusCode = 500;
        return false;
    }

    file.close();
    statusCode = 200;
    return true;
}

long FileUtils::getFileSize(const std::string& path)
{
    struct stat fileInfo;
    if (stat(path.c_str(), &fileInfo) != 0)
        return -1;
    return fileInfo.st_size;
}

bool FileUtils::isFileReadable(const std::string& path)
{
    return access(path.c_str(), R_OK) == 0;
}
