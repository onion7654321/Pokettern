#pragma once
#include "Project.h"

namespace pp {
inline bool isVstHostFormat(AudioPluginFormat& format) {
    return format.getName()=="VST3" || format.getName()=="VST";
}

inline int probeVst3(const File& module, const File& output) {
    AudioPluginFormatManager formats;
    formats.addDefaultFormats();
    KnownPluginList results;
    for (auto* format : formats.getFormats()) {
        if(!isVstHostFormat(*format) || !format->fileMightContainThisPluginType(module.getFullPathName()))continue;
        OwnedArray<PluginDescription> descriptions;
        format->findAllTypesForFile(descriptions, module.getFullPathName());
        for (auto* description : descriptions) results.addType(*description);
    }
    if (auto xml = results.createXml(); xml && xml->writeTo(output)) return 0;
    return 2;
}

class VstScan final : private Timer {
public:
    using Done = std::function<void(KnownPluginList&, const StringArray&)>;
    using Progress = std::function<void(const String&)>;

    ~VstScan() override { cancel(); }

    bool busy() const { return isTimerRunning(); }

    void cancel() {
        stopTimer();
        if (worker && worker->isRunning()) worker->kill();
        worker.reset();
        result.reset();
    }

    void start(StringArray modules, Done done, Progress progress) {
        cancel();
        paths = std::move(modules);
        failures.clear();
        list.clear();
        next = 0;
        finished = std::move(done);
        report = std::move(progress);
        startTimer(60);
    }

private:
    void timerCallback() override {
        if (worker) {
            const bool timedOut = Time::getMillisecondCounterHiRes() - started > 18000.0;
            if (worker->isRunning() && !timedOut) return;
            if (worker->isRunning()) worker->kill();
            auto xml = parseXML(result->getFile());
            if (worker->getExitCode() == 0 && xml && xml->hasTagName("KNOWNPLUGINS")) {
                KnownPluginList one;
                one.recreateFromXml(*xml);
                if (one.getNumTypes() == 0) failures.add(paths[next-1]);
                for (const auto& type : one.getTypes()) list.addType(type);
            } else failures.add(paths[next-1]);
            worker.reset();
            result.reset();
        }
        while (next < paths.size()) {
            auto path = paths[next++];
            if (report) report("Scanning " + String(next) + "/" + String(paths.size()) + "  " + File(path).getFileName());
            result = std::make_unique<TemporaryFile>(".xml");
            worker = std::make_unique<ChildProcess>();
            StringArray args { File::getSpecialLocation(File::currentExecutableFile).getFullPathName(),
                               "--vst3-probe", path, result->getFile().getFullPathName() };
            started = Time::getMillisecondCounterHiRes();
            if (worker->start(args, 0)) return;
            failures.add(path);
            worker.reset();
            result.reset();
        }
        stopTimer();
        auto notify = std::move(finished);
        if (notify) notify(list, failures);
    }

    KnownPluginList list;
    StringArray paths, failures;
    Done finished;
    Progress report;
    std::unique_ptr<ChildProcess> worker;
    std::unique_ptr<TemporaryFile> result;
    double started = 0;
    int next = 0;
};
}
