#ifndef CONFIGPARSER_H
#define CONFIGPARSER_H

#include "Config.h"
#include <string>

class ConfigParser {
public:
    ConfigParser(const std::string& filename);
    ~ConfigParser();

    bool parse(Config& config);

private:
    std::string m_filename;
};

#endif // CONFIGPARSER_H