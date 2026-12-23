#pragma once
#include <jam.h>

#if JAM_WINDOWS
/**
 * @brief Turns a Windows status into a result with a text, because a number alone does not help the user.
 *
 * @param name    The call that returned the status. The failure starts with it.
 * @param status  The status.
 * @return Ok for `ERROR_SUCCESS`, or a failure with the text of the system.
 */
jam::Result getResult (const char* name, ULONG status);
#endif

/**
 * @brief Gives a name to each address of a stack.
 *
 * The name is a frame key. It is a row key in the samples file, so it contains only
 * letters, digits, colons and hyphens. The argument list of a C++ name is not
 * in the key, because it would make the key too long to read.
 *
 * An address without a symbol takes the name of its image. The reader then still
 * sees which library used the time. An address without an image gives a key
 * that is not valid, and Sampler does not count it.
 *
 * A run has many samples but few different addresses. Thus each address and
 * each image is looked up one time only.
 */
class Symbolizer
{
public:
    /** @brief Does no work. The symbols are read when the first address needs them, so an unused image costs nothing. */
    Symbolizer();

    /** @brief Releases all symbols through the members. */
    ~Symbolizer();

#if JAM_MAC || JAM_LINUX
    /**
     * @brief Returns the name of a kernel address.
     *
     * The kernel is one image for all processes, so no process is necessary.
     *
     * @param address  An address in the kernel.
     * @return The key of the function, or of the kernel image when no symbol comes before the address.
     */
    jam::Identifier getOrCreateKernelFrameKey (uint64_t address);

    /**
     * @brief Returns the name of an address in a process.
     *
     * The same address can be a different function in each process, so the process
     * is part of the question. Ask while the process still runs. The system forgets
     * the images of a process that has ended.
     *
     * @param processId  The process of the stack.
     * @param address    An address in that process.
     * @return The key of the function, or of the image when no symbol comes before the address. It is not valid when no image holds the address.
     */
    jam::Identifier getOrCreateUserFrameKey (int processId, uint64_t address);
#endif

#if JAM_WINDOWS
    /** @brief The process that owns the kernel on Windows. All drivers load their symbols into it. */
    static constexpr int kernelProcessId { 4 };

    /**
     * @brief Returns the name of an address in a process or in the kernel.
     *
     * The images must already be there through addImage() or addDrivers().
     *
     * @param processId  The process of the stack, or `kernelProcessId` for a kernel address.
     * @param address    The address.
     * @return The key of the function, or of the module when it has no symbol. It is not valid when no module holds the address.
     */
    jam::Identifier getOrCreateFrameKey (int processId, uint64_t address);

    /**
     * @brief Loads an image when the trace reports it, so that its names stay available after the process ends.
     *
     * The trace gives a path with a device name. The symbol library needs a drive
     * letter, so the function converts the path.
     *
     * @param processId  The process that loaded the image.
     * @param imageBase  The address of the image.
     * @param imageSize  The size of the image, in bytes.
     * @param imagePath  The path from the trace.
     */
    void addImage (int processId, uint64_t imageBase, uint64_t imageSize, std::string_view imagePath);

    /**
     * @brief Loads the drivers that were in memory before the trace started, because no event reports them.
     *
     * @return Ok, or the failure of `EnumDeviceDrivers`.
     */
    jam::Result addDrivers();
#endif

private:
    /** @brief The key of each address that was looked up, for each process. It makes the second look-up of an address cheap. */
    jam::HashMap<int, jam::HashMap<uint64_t, jam::Identifier>> frameKeys;

#if JAM_MAC || JAM_LINUX
    /** @brief The symbols of each image file, sorted by offset. The path is the key, so processes with the same library share them. */
    jam::HashMap<jam::String, jam::Array<std::pair<uint64_t, jam::String>>> imageSymbols;
#endif

#if JAM_LINUX
    /**
     * @brief Returns the name of an address when the region that holds it is known.
     *
     * A region without a file, such as a stack or generated code, has no symbols
     * and gives no name.
     *
     * @param regionText   The line of the process maps for the region.
     * @param regionStart  The first address of the region.
     * @param address      The address.
     * @return The key of the function, or of the image when no symbol comes before the address. It is not valid when the region has no file or does not hold the address.
     */
    jam::Identifier getOrCreateImageFrameKey (std::string_view regionText, uint64_t regionStart, uint64_t address);

    /** @brief The maps lines of each process by start address, from the first look-up. They stay available after the process ends. */
    jam::HashMap<int, jam::Array<std::pair<uint64_t, jam::String>>> regions;
#endif

#if JAM_WINDOWS
    /**
     * @brief Returns the symbol handle of a process and opens it for the first image.
     *
     * @param processId  The process.
     * @return The handle. It is a key for the symbol library and not a handle of the process.
     */
    HANDLE getOrCreateSymbolHandle (int processId);

    /** @brief One guard for each open symbol handle. The library keeps the symbols until the guard closes the handle. */
    jam::HashMap<int, jam::ErasedScopeGuard> symbolHandles;
#endif

    JAM_DECLARE_NON_COPYABLE (Symbolizer)
};
