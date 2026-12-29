#pragma once
#include <string>

struct Note {
    int id = -1;
    std::string title;
    std::string content;
    std::string created_at;
    std::string remind_on;       // YYYY-MM-DD: the day it shows in the calendar; empty = no reminder
};
