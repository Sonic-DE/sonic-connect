/**
 * SPDX-FileCopyrightText: 2013 Albert Vaca <albertvaka@gmail.com>
 *
 * SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
 */

#include "runcommandplugin.h"

#include <KPluginFactory>

#include <QDBusConnection>
#include <QDir>
#include <QJsonDocument>
#include <QProcess>
#include <QSettings>

#include <KShell>
#include <QEventLoop>
#include <QTimer>

#include <core/daemon.h>
#include <core/device.h>
#include <core/networkpacket.h>
#include <core/openconfig.h>

#include <Sonic/Logging/Log>

#include "runcommandoutput.h"

#define PACKET_TYPE_RUNCOMMAND QStringLiteral("kdeconnect.runcommand")

#ifdef Q_OS_WIN
#define COMMAND "cmd"
#define ARGS "/C"
#else
#define COMMAND "/bin/sh"
#define ARGS "-c"
#endif

K_PLUGIN_CLASS_WITH_JSON(RunCommandPlugin, "kdeconnect_runcommand.json")

RunCommandPlugin::RunCommandPlugin(QObject *parent, const QVariantList &args)
    : KdeConnectPlugin(parent, args)
{
    connect(config(), &KdeConnectPluginConfig::configChanged, this, &RunCommandPlugin::sendConfig);
}

void RunCommandPlugin::receivePacket(const NetworkPacket &np)
{
    if (np.get<bool>(QStringLiteral("requestCommandList"), false)) {
        sendConfig();
        return;
    }

    if (np.has(QStringLiteral("key"))) {
        startCommand(np);
    } else if (np.has(QStringLiteral("setup"))) {
        OpenConfig oc;
        oc.openConfiguration(device()->id(), QStringLiteral("kdeconnect_runcommand"));
    } else if (np.has(QStringLiteral("stop"))) {
        if (currentProcess) {
            currentProcess->terminate(); // will trigger onProcessFinished
        }
    }
}

void RunCommandPlugin::startCommand(const NetworkPacket &np)
{
    if (currentProcess) {
        // Only the newest command reports to the device; the older one keeps running
        disconnect(currentProcess, nullptr, this, nullptr);
        currentProcess->closeReadChannel(QProcess::StandardOutput);
        currentProcess->closeReadChannel(QProcess::StandardError);
        currentProcess = nullptr;
    }

    QJsonDocument commandsDocument = QJsonDocument::fromJson(config()->getByteArray(QStringLiteral("commands"), "{}"));
    QJsonObject commands = commandsDocument.object();
    QString key = np.get<QString>(QStringLiteral("key"));
    QJsonValue value = commands[key];
    if (value == QJsonValue::Undefined) {
        sonicWarning() << key << "is not a configured command";
    }
    const QJsonObject commandJson = value.toObject();

    sonicDebug() << "Running:" << COMMAND << ARGS << commandJson[QStringLiteral("command")].toString();
    // No parent: destroying a QProcess kills its command, which has to keep running
    // when the device disconnects or the daemon quits
    auto *process = new QProcess;
#ifdef Q_OS_UNIX
    // A session of its own, like startDetached(), and no SIGPIPE when nobody reads the output anymore
    process->setUnixProcessParameters(QProcess::UnixProcessFlag::CreateNewSession | QProcess::UnixProcessFlag::IgnoreSigPipe);
#endif
    process->setProcessChannelMode(QProcess::SeparateChannels);
    process->setStandardInputFile(QProcess::nullDevice());

    connect(process, &QProcess::readyReadStandardError, this, [this] {
        onProcessReadyReadState(true);
    });
    connect(process, &QProcess::readyReadStandardOutput, this, [this] {
        onProcessReadyReadState(false);
    });
    connect(process, &QProcess::finished, this, &RunCommandPlugin::onProcessFinished);

    connect(process, &QProcess::finished, process, &QObject::deleteLater);
    connect(process, &QProcess::errorOccurred, process, [process](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) {
            sonicWarning() << "Could not start the command:" << process->errorString();
            process->deleteLater();
        }
    });
    connect(this, &QObject::destroyed, process, [process] {
        process->closeReadChannel(QProcess::StandardOutput);
        process->closeReadChannel(QProcess::StandardError);
    });
    currentProcess = process;

    process->start(QStringLiteral(COMMAND), QStringList{QStringLiteral(ARGS), commandJson[QStringLiteral("command")].toString()});
}

void RunCommandPlugin::onProcessFinished(int exitCode, QProcess::ExitStatus exitStatus)
{
    sonicDebug() << "Finished with exit code: " << exitCode << " and status " << exitStatus;
    NetworkPacket npOutput(PACKET_TYPE_RUNCOMMAND_OUTPUT, {{QStringLiteral("commandFinished"), exitCode != EXIT_FAILURE}});
    sendPacket(npOutput);
    currentProcess = nullptr;
}

void RunCommandPlugin::onProcessReadyReadState(const bool isErrorOutput)
{
    auto *process = qobject_cast<QProcess *>(sender());
    if (!process) {
        return;
    }

    if (isErrorOutput) {
        process->setReadChannel(QProcess::StandardError);
    } else {
        process->setReadChannel(QProcess::StandardOutput);
    }

    QTextStream stream(process);
    QList<QString> output;
    QList<QString> empty;
    while (!stream.atEnd()) {
        output.append(stream.readLine());
        if (output.size() == 5) {
            if (isErrorOutput) {
                sendOutput(empty, output);
            } else {
                sendOutput(output, empty);
            }
            output.clear();
        }
    }
    if (!output.isEmpty()) {
        if (isErrorOutput) {
            sendOutput(empty, output);
        } else {
            sendOutput(output, empty);
        }
    }
}

void RunCommandPlugin::sendOutput(const QStringList &standard, const QStringList &error) const
{
    // The output itself stays out of the log, it can be private
    sonicDebug() << "Sending" << standard.size() << "lines of stdout and" << error.size() << "lines of stderr";
    NetworkPacket npOutput(PACKET_TYPE_RUNCOMMAND_OUTPUT, {{QStringLiteral("stdout"), standard}, {QStringLiteral("stderr"), error}});
    sendPacket(npOutput);
}

void RunCommandPlugin::connected()
{
    sendConfig();
}

void RunCommandPlugin::sendConfig()
{
    QString commands = config()->getString(QStringLiteral("commands"), QStringLiteral("{}"));
    NetworkPacket np(PACKET_TYPE_RUNCOMMAND, {{QStringLiteral("commandList"), commands}});
    np.set<bool>(QStringLiteral("canAddCommand"), true);

    sendPacket(np);
}

#include "moc_runcommandplugin.cpp"
#include "runcommandplugin.moc"
