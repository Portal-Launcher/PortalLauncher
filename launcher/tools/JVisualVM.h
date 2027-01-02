#pragma once

#include "BaseProfiler.h"

class JVisualVMFactory : public BaseProfilerFactory {
   public:
    QString name() const override { return "VisualVM"; }
    // The one somebody chose, or the one on the PATH. Looking there goes through every folder of it, so nobody does at
    // the start.
    static QString path(SettingsObject* settings);
    void registerSettings(SettingsObject* settings) override;
    BaseExternalTool* createTool(BaseInstance* instance, QObject* parent = 0) override;
    bool check(QString* error) override;
    bool check(const QString& path, QString* error) override;
};
