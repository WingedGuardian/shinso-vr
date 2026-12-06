// Scoped compile-time log routing. Outside a combined tick, forward unchanged.
struct ButoTickCapture {std::string phases;std::size_t records=0;bool failed=false;};
thread_local ButoTickCapture* butoTickCapture=nullptr;
struct ButoLogRoute {
    template<class... T> static void info(fmt::format_string<T...> pattern,T&&... args) {
        if(!butoTickCapture){::spdlog::info(pattern,std::forward<T>(args)...);return;}
        try {
            if(butoTickCapture->records++)butoTickCapture->phases+=" | ";
            butoTickCapture->phases+=fmt::format(pattern,std::forward<T>(args)...);
        } catch(...) {butoTickCapture->failed=true;}
    }
};
struct ButoTickCaptureScope {
    ButoTickCapture* previous=butoTickCapture;
    explicit ButoTickCaptureScope(ButoTickCapture& value) noexcept {butoTickCapture=&value;}
    ~ButoTickCaptureScope(){butoTickCapture=previous;}
};
std::mutex butoTickMutex;
