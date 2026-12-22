extern "C" void view_recover(int id,int whole){
    if(closing)return;
    ULONGLONG now=GetTickCount64();
    if(!whole){
        if(recoveryQueued)return;
        auto t=find_tab(id);
        if(!t||!t->recovering||!t->web)return;
        t->recovering=false;
        if(t->lastCrash&&now-t->lastCrash<15000){
            PostMessageW(parent,SWV_NOTICE,4,0);return;
        }
        t->lastCrash=now;
        if(FAILED(t->web->Reload()))PostMessageW(parent,SWV_NOTICE,4,0);
        return;
    }
    recoveryQueued=false;
    bool rapid=lastRestart&&now-lastRestart<15000;
    lastRestart=now;
    for(auto& item:tabs){
        auto old=item.second;
        auto t=std::make_shared<Tab>();
        t->id=old->id;t->muted=old->muted;
        auto url=old->lastURL.empty()?old->pending:old->lastURL;
        if(library_ui::page(url)){
            t->pending=t->lastURL=url;
            t->parked=t->id!=active;
        }else browser_tab_source(t->id,L"about:blank");
        browser_indicator(t->id,FALSE);
        browser_icon(t->id,nullptr);
        release_tab(old);item.second=t;
    }
    if(spare)spare->Close();
    spare.Reset();sessionProfile.Reset();env.Reset();profileDirty=true;booting=false;
    if(rapid){PostMessageW(parent,SWV_NOTICE,4,0);return;}
    auto t=current();
    if(t&&!request_engine(t))PostMessageW(parent,SWV_ERROR,0,0);
}
