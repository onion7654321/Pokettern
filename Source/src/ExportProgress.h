#pragma once

namespace pp {
class ExportProgress final : public ThreadWithProgressWindow {
public:
    using Task=std::function<String(ExportProgress&)>;
    ExportProgress(Component& owner,Task task,std::function<void(String)> finished)
        : ThreadWithProgressWindow("Export",true,false,10000,{},&owner),
          work(std::move(task)), complete(std::move(finished)) {
        getAlertWindow()->setLookAndFeel(&owner.getLookAndFeel());
        setStatusMessage("Preparing export...");
        setProgress(0.);
    }
    void run() override {
        try {
            outcome=work(*this);
            setProgress(1.);
        }catch(const std::exception& ex){
            outcome="Export failed. "+String(ex.what());
        }catch(...){
            outcome="Export failed.";
        }
    }
    void threadComplete(bool) override {
        complete(std::move(outcome));
    }
private:
    Task work;
    std::function<void(String)> complete;
    String outcome;
};
}
