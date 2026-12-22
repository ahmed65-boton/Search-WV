export "qs_search_base" fn search_base(provider: i32) -> const u8[:] {
    if provider == 1 {
        "https://duckduckgo.com/?q="
    } else {
        "https://www.google.com/search?q="
    }
}