#pragma once

#include <string>

#ifndef LOG_DELTA_PS_DIR
#define LOG_DELTA_PS_DIR "./ps"
#endif

inline std::string log_delta_ps_path(const std::string &fileName)
{
    return std::string(LOG_DELTA_PS_DIR) + "/" + fileName;
}
