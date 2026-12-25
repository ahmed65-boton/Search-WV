#pragma once
#include <stdint.h>
#include <string.h>
static const uint8_t *qs_search_base(int32_t provider,int64_t *n){
    const char *url=provider==1?"https://duckduckgo.com/?q=":"https://www.google.com/search?q=";
    *n=(int64_t)strlen(url);
    return (const uint8_t*)url;
}
