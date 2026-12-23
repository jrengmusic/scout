#pragma once
#include <jam.h>
#include "Symbolizer.h"
#include "generated/Generated.h"

#if JAM_WINDOWS
#include <initguid.h>
#include <evntcons.h>
#endif

#if JAM_MAC
/**
 * @brief One record of the kernel trace buffer, declared here because no public SDK header gives the layout.
 *
 * The kernel fills an array of these records directly. A wrong size would move
 * every field of every later record, so the build checks the size.
 */
struct kd_buf
{
    /** @brief The time of the event, in kernel timer ticks. */
    uint64_t timestamp;

    /** @brief The first argument. The event in `debugid` gives its meaning. */
    uint64_t arg1;

    /** @brief The second argument. The event in `debugid` gives its meaning. */
    uint64_t arg2;

    /** @brief The third argument. The event in `debugid` gives its meaning. */
    uint64_t arg3;

    /** @brief The fourth argument. The event in `debugid` gives its meaning. */
    uint64_t arg4;

    /** @brief The fifth argument. The event in `debugid` gives its meaning. */
    uint64_t arg5;

    /** @brief The event. It selects the function that reads the record. */
    uint32_t debugid;

    /** @brief The CPU of the event. The records of one sample belong together only through it. */
    uint32_t cpuid;

    /** @brief Space that the kernel reserves. scout does not read it. */
    uint64_t unused;
};

static_assert (sizeof (kd_buf) == 64);
#endif

/**
 * @brief Shows where a command spends its time, without a change to the command.
 *
 * A benchmark says how long a command takes. It does not say why. The sampler
 * asks the kernel for the stacks of the command and counts the functions in them.
 * It gives two tables, because time has two forms:
 * - `sample` has the stacks at a fixed interval. It shows the work on the CPU.
 * - `cswitch` has the stacks at each context switch. It shows the waits, which a
 *   timer sample does not see.
 *
 * Only the processes that scout started count. Other work on the machine does not
 * change the tables.
 *
 * Use one object for one command. The constructor starts the session, so the
 * command must start after it. Then call drain(), and after it getSamples().
 * The object needs the rights of the superuser or of an administrator.
 */
class Sampler : private jam::Thread
{
public:
#if JAM_MAC
    /** @brief The smallest stack depth for macOS. Validator reads it, so a wrong manifest fails before a build starts. */
    static constexpr int minimumStackDepth { 2 };

    /** @brief The largest stack depth for macOS. Each platform has its own limit. */
    static constexpr int maximumStackDepth { 128 };
#endif

#if JAM_LINUX
    /** @brief The smallest stack depth for Linux. Validator reads it, so a wrong manifest fails before a build starts. */
    static constexpr int minimumStackDepth { 1 };

    /** @brief The largest stack depth for Linux. Each platform has its own limit. */
    static constexpr int maximumStackDepth { 127 };
#endif

#if JAM_WINDOWS
    /** @brief The smallest stack depth for Windows. Validator reads it, so a wrong manifest fails before a build starts. */
    static constexpr int minimumStackDepth { 1 };

    /** @brief The largest stack depth for Windows. Each platform has its own limit. */
    static constexpr int maximumStackDepth { 192 };
#endif

    /** @brief The smallest interval, in milliseconds. It is the same on each platform, so a manifest stays portable. */
    static constexpr int minimumIntervalMs { 1 };

    /**
     * @brief Starts the session first and the reader second, because a reader without a session has nothing to read.
     *
     * A constructor cannot return a failure. The object keeps it, and drain()
     * returns it.
     *
     * @param sampleTable  The `sample` table of the manifest, after Validator accepted its `intervalMs` and `stackDepth`.
     */
    explicit Sampler (const jam::Properties& sampleTable);

    /**
     * @brief Gives the sampling resources back to the kernel, also when drain() was not called.
     *
     * On macOS the session stops before the thread. The thread reads until the
     * buffer is empty, and an active session would continue to fill it.
     */
    ~Sampler() override;

    /**
     * @brief Stops the sampling, then waits until the reader has taken each record that remains.
     *
     * The order is important. A stop of the reader before the sampling would lose
     * the end of the command. The wait has no limit, because an incomplete table
     * looks the same as a complete one.
     *
     * Call it one time, after the command ends.
     *
     * @return Ok, or the first failure of the start, the stop or the reads.
     */
    jam::Result drain();

    /**
     * @brief Returns the counts in the form that the samples file of a program also has.
     *
     * ProfileReport reads one form only, so stacks and program timings appear in the
     * report in the same way.
     *
     * The `dropped` row counts the losses that the kernel reported. It tells the
     * reader how far to trust the table.
     *
     * @pre drain() has returned. The reader thread writes the counts until then.
     *
     * @return A `samples` tree with one table for each form of time and one row for each frame key.
     */
    jam::Properties getSamples() const;

private:
    /**
     * @brief Takes the records while the command runs, because the kernel buffer has a limited size.
     *
     * The end of the session does not end the work. The function first takes the
     * records that remain.
     */
    void run() override;

    /**
     * @brief Counts one sample for each function in its stack.
     *
     * The keys are a set. A recursive function is in one stack many times, but the
     * sample is still one sample. Without the set, its count could be larger than the
     * number of samples.
     *
     * A key that is not valid has no name to show, so it does not count.
     *
     * @param tableType   The table that receives the counts.
     * @param sampleKeys  The functions of one stack.
     * @param weight      The number of samples that this stack represents. It is more than 1 when one user stack answers many samples.
     */
    void addCounts (const jam::Identifier& tableType, const jam::HashSet<jam::Identifier>& sampleKeys, int weight);

    /** @brief Gives the addresses their names. It lives as long as the session, so it looks up each address of a process one time. */
    Symbolizer symbolizer;

#if JAM_MAC || JAM_WINDOWS
    /** @brief The processes that scout started. The kernel reports all processes here, so this set selects the samples that count. */
    jam::HashSet<int> descendants;
#endif

#if JAM_MAC
    /**
     * @brief Gives each record to the function for its event.
     *
     * One sample is a sequence of records: start, thread, stack header, stack
     * frames and end. The functions below build it one record at a time. Other
     * events can be in the buffer, and they have no effect.
     *
     * @param records      The records, in the order of the buffer.
     * @param recordCount  The number of records.
     */
    void addRecords (const kd_buf* records, int recordCount);

    /**
     * @brief Starts a new sample on the CPU of the record.
     *
     * It replaces a sample that is still open there. The end of that sample was
     * lost, so it can never be complete.
     *
     * @param record  The start event.
     */
    void addSampleStart (const kd_buf& record);

    /**
     * @brief Notes the process of the open sample, which later decides if the sample counts.
     *
     * @param record  The thread information event.
     */
    void addThreadInfo (const kd_buf& record);

    /**
     * @brief Notes the length and the side of the stack that follows.
     *
     * The frame records have a fixed size and can end with unused slots. Only the
     * header says how many frames are real.
     *
     * @param record  A kernel or user stack header.
     */
    void addStackHeader (const kd_buf& record);

    /**
     * @brief Adds frames to the open sample until it has the length that the header gave.
     *
     * @param record  A record with frames of a kernel or user stack.
     */
    void addStackFrames (const kd_buf& record);

    /**
     * @brief Counts the open sample when its process is one that scout started, then closes it.
     *
     * The kernel and the user stack need different symbols and different rules, so
     * each goes to its own function.
     *
     * @param record  The end event.
     */
    void addSampleEnd (const kd_buf& record);

    /**
     * @brief Counts a kernel stack, and remembers that its user stack comes later.
     *
     * A flag in the end event says that the user stack is not in this sample. It
     * arrives later as a sample of the same thread. The note connects that later
     * stack with this sample.
     *
     * @param bracket    The closed sample.
     * @param metaFlags  The flags of the end event.
     */
    void addKernelSamples (const jam::Array<uint64_t>& bracket, uint64_t metaFlags);

    /**
     * @brief Counts a user stack for each sample that waits for it.
     *
     * A thread can collect many samples before it returns to user code. All of them
     * share one user stack, so the stack counts with the number of samples that
     * waited. A stack that no sample waits for belongs to its own sample.
     *
     * @param bracket  The closed sample.
     */
    void addUserSamples (const jam::Array<uint64_t>& bracket);

    /**
     * @brief Reads from the kernel buffer and keeps a failure for drain().
     *
     * The thread has no caller that could receive the failure. A result of zero
     * also ends the last read loop.
     *
     * @param records   The array that the kernel fills.
     * @param capacity  The number of records that fit into it.
     * @return The number of records, or zero after a failure.
     */
    int readRecords (kd_buf* records, int capacity);

    /**
     * @brief Counts one report of lost events.
     *
     * The buffer does not say which kind of sample is lost, so the count goes to the
     * `sample` table.
     *
     * @param record  The lost events event.
     */
    void addLostEvents (const kd_buf& record);

    /**
     * @brief Finds the processes that scout started, again and again while the command runs.
     *
     * A command can start processes at any time, and the trace filter selects no
     * event for that. The function follows the parent of each process up to scout.
     */
    void setDescendants();

    /** @brief The open sample of each CPU. The CPUs write into one buffer, so their records are mixed. */
    jam::HashMap<uint32_t, jam::Array<uint64_t>> brackets;

    /** @brief The samples that wait for their user stack, for each thread and each form of time. */
    jam::HashMap<uint64_t, jam::HashMap<uint64_t, int>> pendingUserSamples;

    /** @brief The first read failure. drain() returns it after the thread has ended. */
    jam::Result reading { jam::Result::ok() };
#endif

#if JAM_WINDOWS
    /**
     * @brief Gives each event to the function for it.
     *
     * The function is static because the consumer of Windows takes a plain function
     * pointer. The sampler comes back through the user context of the record.
     *
     * @param record  The event.
     */
    static void WINAPI addRecord (PEVENT_RECORD record);

    /**
     * @brief Starts the trace and stops it again when a later step fails.
     *
     * A trace session belongs to the system and not to the process. Without the
     * stop, a failed start would leave a session behind.
     *
     * The drivers load here, because no image event comes for a driver that is
     * already in memory.
     *
     * @param intervalMs  The time between two samples, in milliseconds.
     * @return Ok, or the failure of the first step that failed.
     */
    jam::Result startSession (int intervalMs);

    /**
     * @brief Opens the live reader of the trace, so that no trace file is necessary.
     *
     * @return Ok, or the failure of `OpenTrace`.
     */
    jam::Result openConsumer();

    /**
     * @brief Remembers a sample until its stack arrives.
     *
     * Windows sends the stack as a separate event after the sample. That event does
     * not say if a timer or a context switch caused it.
     *
     * @param record  A timer sample or a context switch.
     */
    void addOrigin (const EVENT_RECORD& record);

    /**
     * @brief Counts a stack when its sample is known and its process is one that scout started.
     *
     * The time stamp connects the two events. A stack with a different time stamp
     * belongs to another event, and its table is not known.
     *
     * @param record  The stack event.
     */
    void addStack (const EVENT_RECORD& record);

    /**
     * @brief Counts the functions of a stack that can hold kernel and user frames together.
     *
     * The address of a frame shows its side. Kernel frames take their names from the
     * kernel process, because the drivers are loaded there.
     *
     * @param tableType   The table that receives the counts.
     * @param processId   The process of the stack.
     * @param stack       The first frame address.
     * @param frameCount  The number of frames.
     */
    void addFrames (const jam::Identifier& tableType, int processId, const void* stack, int frameCount);

    /**
     * @brief Adds a new process when scout, or a process that scout started, is its parent.
     *
     * @param record  The process start event.
     */
    void addDescendant (const EVENT_RECORD& record);

    /**
     * @brief Loads the symbols of an image when the event comes, because the first stack can need them immediately after it.
     *
     * @param record  The image load event.
     */
    void addImage (const EVENT_RECORD& record);

    /** @brief The largest number of frames that count. The trace session takes no depth, so the sampler applies it to each stack. */
    const int stackDepth;

    /** @brief The live reader of the trace. */
    PROCESSTRACE_HANDLE consumer { INVALID_PROCESSTRACE_HANDLE };

    /** @brief The time stamp and the event of the last sample of each processor. The stack event that follows needs both. */
    jam::HashMap<uint16_t, jam::Array<uint64_t>> origins;
#endif

#if JAM_LINUX
    /**
     * @brief Opens one timer event and one context switch event for each CPU, then enables all of them together.
     *
     * Each CPU has its own ring, so the reader needs no order between the CPUs. The
     * events inherit to the processes that scout starts, so no list of processes is
     * necessary here.
     *
     * @param intervalMs  The time between two samples, in milliseconds.
     * @param stackDepth  The number of frames that the kernel keeps.
     * @return Ok, or the first failure. It is `not found` when the trace file system has no context switch event.
     */
    jam::Result startSession (int intervalMs, int stackDepth);

    /**
     * @brief Starts or stops all events, so that both tables cover the same time.
     *
     * @param shouldEnable  True to start the events.
     */
    void setEnabled (bool shouldEnable);

    /**
     * @brief Reads each ring one time. The kind of the ring decides the table, because the records do not carry it.
     */
    void addAllRecords();

    /**
     * @brief Reads the new records of one ring and then gives the space back to the kernel.
     *
     * The tail moves only after the last read. The kernel can write over all bytes
     * before the tail.
     *
     * @param ring       The ring of one event on one CPU.
     * @param tableType  The table for its records.
     */
    void addRecords (void* ring, const jam::Identifier& tableType);

    /**
     * @brief Counts a sample, but not when it comes from scout. The events start in scout and also see it.
     *
     * @param ring       The ring with the record.
     * @param position   The position of the record. It grows without end, and each read wraps it.
     * @param tableType  The table that receives the counts.
     */
    void addSample (const void* ring, uint64_t position, const jam::Identifier& tableType);

    /**
     * @brief Adds the lost events of a ring to its own table, because each ring loses events alone.
     *
     * @param ring       The ring with the record.
     * @param position   The position of the record.
     * @param tableType  The table that receives the count.
     */
    void addLost (const void* ring, uint64_t position, const jam::Identifier& tableType);

    /**
     * @brief Counts the functions of a call chain that holds the kernel and the user part together.
     *
     * A marker in the chain divides the two parts. Each part needs its own symbols.
     *
     * @param ring       The ring with the record.
     * @param position   The position of the record.
     * @param processId  The process of the sample.
     * @param tableType  The table that receives the counts.
     */
    void addFrames (const void* ring, uint64_t position, int processId, const jam::Identifier& tableType);

    /** @brief The timer event of each CPU, as a file descriptor. */
    jam::Array<int> clockEvents;

    /** @brief The context switch event of each CPU, as a file descriptor. */
    jam::Array<int> switchEvents;

    /** @brief The ring of each timer event. The deleter removes the memory map. */
    jam::Array<std::unique_ptr<void, void (*) (void*)>> clockRings;

    /** @brief The ring of each context switch event. The deleter removes the memory map. */
    jam::Array<std::unique_ptr<void, void (*) (void*)>> switchRings;
#endif

    /** @brief The result of the start. It is kept, because the constructor cannot return it. */
    const jam::Result session;

    /** @brief The number of samples for each function in each table. Only the reader thread writes it while the command runs, so it needs no lock. */
    jam::HashMap<jam::Identifier, jam::HashMap<jam::Identifier, int>> counts;

    JAM_DECLARE_NON_COPYABLE (Sampler)
};
