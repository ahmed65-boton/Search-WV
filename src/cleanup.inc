static unsigned cleanAttempts=0;
static bool clearFailed=false;
extern "C" void view_timeout(void){if(!finished){clearFailed=true;view_finish_close();}}
extern "C" void view_maintenance(void){
    if(!finished)return;
    KillTimer(parent,SWV_CLEAN_WAIT);
    bool left=false;
    if(!session.empty()){
        remove_session(session);
        left=GetFileAttributesW(session.c_str())!=INVALID_FILE_ATTRIBUTES;
        if(left&&++cleanAttempts<12&&SetTimer(parent,SWV_CLEAN_WAIT,350,nullptr))return;
    }
    session.clear();
    if(left||clearFailed)swvp_dialog(parent,
        L"Could not finish clearing all temporary files. Close other Search WV windows and check the session folder.",
        L"Search WV",MB_ICONWARNING);
    PostMessageW(parent,SWV_CLOSED,0,0);
}
