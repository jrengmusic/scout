/**
 * @file ToolServer.h
 * @brief The MCP side of scout, which gives an agent the same runs as the command line.
 */

#pragma once
#include <jam.h>
#include "generated/Generated.h"

/**
 * @class ToolServer
 * @brief Serves the run tool over stdin and stdout, with one child scout for each call.
 *
 * A run never happens in this process. Four facts make a child necessary:
 * - The stdout of this process carries the protocol. A run writes its own text to stdout.
 * - A run changes its process group or its job, and stays changed.
 * - A sampling run needs the rights of the superuser. The server must not have them.
 * - A cancelled run must end at once. A process can be killed, a thread cannot.
 *
 * The child is the installed scout, started with one manifest. Thus the tool and
 * the command line cannot give different results.
 *
 * All members belong to the message thread. The reader of a child runs on
 * another thread and reaches this object only through the atomic slots of its Run.
 */
class ToolServer : public jam::ApplicationBase,
                   private jam::Properties::Listener,
                   private jam::AsyncUpdater
{
public:
    /**
     * @brief Connects the tool, the cancel notice and the end of the input before the first message can arrive.
     *
     * The input closes when the client goes away. The object then ends all runs
     * and the application, because no one is left to read a result.
     */
    ToolServer();

    /**
     * @brief Stops the listener first, because the runs change the tree while they are destroyed.
     */
    ~ToolServer() override;

    /**
     * @brief Names the application for the base type, which needs a name for the process.
     *
     * @return The project name.
     */
    const jam::String getApplicationName() override;

    /**
     * @brief Gives the version for the base type.
     *
     * @return The project version.
     */
    const jam::String getApplicationVersion() override;

    /**
     * @brief Opens the server when the message loop is ready, because each reply is made on that loop.
     */
    void initialise (const jam::String&) override;

    /**
     * @brief Does nothing, because each member releases its own resource. The base type needs the function.
     */
    void shutdown() override;

private:
    /**
     * @struct Run
     * @brief Owns all parts of one tool call, so that one erase ends the call completely.
     *
     * The data goes one way. The reader thread stores a value in a slot. The
     * attachment of the slot copies it into the row on the message thread. The
     * server listens to the row. No part needs a lock.
     *
     * The order of the members is important. The client is last, so it is
     * destroyed first. Its reader is stopped before the slots that it writes are gone.
     */
    struct Run
    {
        /**
         * @brief Puts the row into the tree of the server, where the server listens for its changes.
         *
         * The exit code is stored before the open state. The attachment of the open
         * state reads both, so a closed run always has its exit code.
         *
         * @param newModel      The tree that receives the row.
         * @param newRequestId  The identifier of the call. The row carries it, so that a change of the row leads back to this object.
         */
        Run (jam::Model& newModel, const jam::String& newRequestId);

        /** @brief Takes the row out of the tree, so that the tree holds only the calls that still run. */
        ~Run();

        /** @brief The state of the call that the message thread sees: the identifier, the message count, the exit code and the open state. */
        jam::Properties row { jam::Identifier::toType (Id::run) };

        /** @brief The atomic slots between the reader thread and the message thread. The reader never touches the row itself. */
        jam::Parameters parameters;

        /** @brief The number of reads. It is a count and not a size, because two reads of the same size must still be two changes. */
        const int numMessagesSlot { parameters.addInt (Id::run, Id::numMessages, 0) };

        /** @brief The exit code of the child. It has no attachment, because it means nothing before the child ends. */
        const int exitCodeSlot { parameters.addInt (Id::run, Id::exitCode, 0) };

        /** @brief The open state. It goes to 0 one time, after the exit code is in place. */
        const int isOpenSlot { parameters.addInt (Id::run, Id::isOpen, 1) };

        /** @brief The output of the child for the final reply, up to `jam::Subprocess::byteCap`. A long build log would otherwise fill the context of the agent. */
        jam::MemoryBlock capture;

        /** @brief Tells the row about new output, which makes the server read it. */
        jam::Parameters::Attachment numMessagesAttachment { parameters,
                                                            Id::run,
                                                            Id::numMessages,
                                                            [this] (const jam::PropertyValue& value)
                                                            {
                                                                row.setProperty (Id::numMessages, value);
                                                            } };

        /** @brief Tells the row about the end of the child. It writes the exit code first, because the change of the open state makes the server reply. */
        jam::Parameters::Attachment isOpenAttachment { parameters,
                                                       Id::run,
                                                       Id::isOpen,
                                                       [this] (const jam::PropertyValue& value)
                                                       {
                                                           row.setProperty (Id::exitCode, jam::PropertyValue { parameters.load<int> (exitCodeSlot) });
                                                           row.setProperty (Id::isOpen, value);
                                                       } };

        /** @brief The child scout and its output. Its destruction ends the child, which is how a cancel works. */
        jam::StdioClient client;

        JAM_DECLARE_NON_COPYABLE (Run)
    };

    /**
     * @brief Starts one run for one tool call, or replies with the reason why it cannot start.
     *
     * The path must be absolute, because the client does not know the working
     * folder of this process. The checks happen here, before the child starts, so
     * that the reply names the fault and not the guide that a child prints for a
     * missing manifest.
     *
     * A manifest with a `sample` table starts through `sudo -n`, because the kernel
     * gives stacks only to the superuser. The option `-n` makes sudo fail at once
     * when it needs a password. Nobody can type one here.
     *
     * @param requestId  The identifier of the call. The reply and the cancel notice use it.
     * @param document   The request document that owns the text of @p arguments.
     * @param arguments  The arguments of the call. The schema of the tool already makes sure that `manifest` exists.
     */
    void runTool (const jam::String& requestId, const jam::JsonDocument& document, const jam::Document::Element& arguments);

    /**
     * @brief Reads the new output of a run, keeps it for the reply and shows its last line as progress.
     *
     * A run can take minutes, and a client that hears nothing can give up. The last
     * line that is not blank says what the run does now. The total of the
     * progress stays 0, because nobody knows the length of a build.
     *
     * All bytes are taken from the ring, also after the capture is full. The
     * child would otherwise wait for a reader and never end.
     *
     * @param run  The run that has new output.
     */
    void appendOutput (Run& run);

    /**
     * @brief Reacts to a change of a row: it reads new output, or it sends the reply when the child has ended.
     *
     * A change can arrive for a call that is already cancelled. Its run is no longer in
     * `runs`, so the change has no effect and no reply goes out.
     *
     * The output is read one more time before the reply, because the last bytes and
     * the exit can come together.
     *
     * The change comes from an attachment that the run itself owns. Thus the run is
     * not destroyed here. It moves to `closedRuns`, and handleAsyncUpdate()
     * destroys it.
     *
     * @param tree      The row that changed.
     * @param property  The property that changed.
     */
    void propertyChanged (jam::Properties& tree, const jam::Identifier& property) override;

    /** @brief Destroys the closed runs from the message loop, after the callback of each run has returned. */
    void handleAsyncUpdate() override;

    /** @brief The size of the output ring of a child, in bytes. It is large, so that a fast build does not wait while the message thread is busy. */
    static constexpr int bufferSize { 1 << 20 };

    /** @brief The longest wait between two reads, in milliseconds. It is zero, so that progress shows the run as it is now. */
    static constexpr double maximumPeriodMilliseconds { 0.0 };

    /** @brief The tree of all open calls. One listener on its root sees each call, so no run needs a pointer to the server. */
    jam::Model model { Id::run };

    /** @brief The protocol. The tool list is a generated file, so the text that an agent reads comes from the same source as the printed guide. */
    jam::ModelContextServer server { BinaryData::getString (files::scoutTools), ProjectInfo::projectName, ProjectInfo::versionString };

    /** @brief The calls that still run, by identifier. A call that is not here gets no reply. */
    jam::HashMap<jam::String, std::unique_ptr<Run>> runs;

    /** @brief The calls that have their reply but are still inside their own callback. handleAsyncUpdate() empties it. */
    jam::Owner<Run> closedRuns;

    JAM_DECLARE_NON_COPYABLE (ToolServer)
};
