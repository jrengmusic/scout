#include "Symbolizer.h"

static jam::Identifier getFrameKey (std::string_view frameName)
{
    static constexpr std::string_view allowedCharacters { "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789:-" };
    static constexpr std::string_view argumentsOpening { "(" };
    static constexpr char disallowedReplacement { '-' };

    const auto prefix { jam::String { frameName }.upToLast (argumentsOpening) };
    const auto prefixView { jam::Strings::getView (prefix) };
    jam::String key;
    key.reserve (prefixView.size());

    for (const auto character : prefixView)
        key.pushBack (allowedCharacters.find (character) != std::string_view::npos ? character : disallowedReplacement);

    return key.isEmpty() ? jam::Identifier {} : jam::Identifier { key.c_str() };
}

#if JUCE_MAC or JUCE_LINUX
#include <cxxabi.h>

static constexpr int kernelProcessId { 0 };

static jam::String getDemangledName (const jam::String& symbolName)
{
    int status {};
    const std::unique_ptr<char, void (*) (void*)> demangled { abi::__cxa_demangle (symbolName.c_str(), nullptr, nullptr, &status), std::free };

    return status == 0 ? jam::String { demangled.get() } : symbolName;
}

static jam::Identifier getFrameKey (const std::map<juce::uint64, jam::String>& symbols, juce::uint64 offset, std::string_view imageName)
{
    const auto symbol { symbols.upper_bound (offset) };

    if (symbol != symbols.begin())
    {
        const auto& [symbolOffset, symbolName] = *std::prev (symbol);
        return getFrameKey (getDemangledName (symbolName));
    }

    return getFrameKey (imageName);
}
#endif

#if JUCE_MAC
#include <sys/sysctl.h>
#include <libproc.h>
#include <sys/proc_info.h>
#include <mach-o/loader.h>
#include <mach-o/nlist.h>
#include <mach-o/fat.h>

#if defined (__arm64__)
static constexpr cpu_type_t hostCpuType { CPU_TYPE_ARM64 };
#else
static constexpr cpu_type_t hostCpuType { CPU_TYPE_X86_64 };
#endif

static juce::File getKernelFile()
{
    static constexpr const char* versionName { "kern.version" };
    static constexpr std::string_view kernelsFolder { "/System/Library/Kernels" };
    static constexpr std::string_view armReleaseToken { "RELEASE_ARM64_" };
    static constexpr std::string_view releaseKernelPrefix { "kernel.release." };
    static constexpr std::string_view defaultKernelName { "kernel" };

    size_t size {};
    [[maybe_unused]] const auto sizeStatus { sysctlbyname (versionName, nullptr, &size, nullptr, 0) };

    jassert (sizeStatus == 0);

    juce::HeapBlock<char> version { size };
    [[maybe_unused]] const auto versionStatus { sysctlbyname (versionName, version.get(), &size, nullptr, 0) };

    jassert (versionStatus == 0);

    const auto kernelsDirectory { juce::File (jam::String { kernelsFolder }.toJuceString()) };
    const auto versionText { jam::String { version.get() } };
    const auto kernelName { versionText.contains (armReleaseToken)
                            ? jam::String { releaseKernelPrefix } + versionText.from (armReleaseToken).toLowerCase()
                            : jam::String { defaultKernelName } };
    const auto kernelFile { kernelsDirectory.getChildFile (kernelName.toJuceString()) };

    jassert (kernelFile.existsAsFile());

    return kernelFile;
}

static const jam::String& getKernelImageName()
{
    static const jam::String imageName { getKernelFile().getFileName() };

    return imageName;
}

static const load_command* getCommand (const void* data, size_t size, const std::function<bool (const load_command*)>& isMatch)
{
    const auto* base { static_cast<const char*> (data) };
    const auto* header { static_cast<const mach_header_64*> (data) };

    if (size > sizeof (mach_header_64) and header->magic == MH_MAGIC_64)
    {
        auto offset { sizeof (mach_header_64) };

        for (uint32_t index { 0 }; index < header->ncmds; ++index)
        {
            const void* location { base + offset };
            const auto* command { static_cast<const load_command*> (location) };

            if (isMatch (command)) return command;

            offset += command->cmdsize;
        }
    }

    return nullptr;
}

static juce::uint64 getTextAddress (const load_command* command)
{
    const void* location { command };
    const auto* segment { static_cast<const segment_command_64*> (location) };

    if (command->cmd == LC_SEGMENT_64 and std::string_view { segment->segname, strnlen (segment->segname, sizeof (segment->segname)) }.compare (SEG_TEXT) == 0)
        return segment->vmaddr;

    return 0;
}

static jam::String getSymbolName (const char* text)
{
    const jam::String symbolName { text };

    return symbolName.startsWith ('_') ? symbolName.substring (1) : symbolName;
}

static std::map<juce::uint64, jam::String> getTableSymbols (const char* base, const symtab_command* table, juce::uint64 textAddress)
{
    std::map<juce::uint64, jam::String> symbols;
    const void* entriesLocation { base + table->symoff };
    const auto* entries { static_cast<const nlist_64*> (entriesLocation) };

    for (const auto* entry { entries }; entry != entries + table->nsyms; ++entry)
        if ((entry->n_type & (N_STAB | N_TYPE)) == N_SECT)
            symbols.try_emplace (entry->n_value - textAddress, getSymbolName (base + table->stroff + entry->n_un.n_strx));

    return symbols;
}

static std::map<juce::uint64, jam::String> getSliceSymbols (const char* data, size_t size)
{
    const auto* tableCommand { getCommand (data, size, [] (const load_command* command) { return command->cmd == LC_SYMTAB; }) };
    const auto* textCommand { getCommand (data, size, [] (const load_command* command) { return getTextAddress (command) != 0; }) };

    if (tableCommand != nullptr)
    {
        const void* tableLocation { tableCommand };
        const juce::uint64 textAddress { textCommand != nullptr ? getTextAddress (textCommand) : 0 };

        return getTableSymbols (data, static_cast<const symtab_command*> (tableLocation), textAddress);
    }

    return {};
}

static std::map<juce::uint64, jam::String> getSymbols (const juce::MemoryBlock& image)
{
    const auto* data { static_cast<const char*> (image.getData()) };
    const auto* header { static_cast<const fat_header*> (image.getData()) };

    if (image.getSize() > sizeof (fat_header) and OSSwapBigToHostInt32 (header->magic) == FAT_MAGIC)
    {
        const void* archsLocation { data + sizeof (fat_header) };
        const auto* archs { static_cast<const fat_arch*> (archsLocation) };

        for (uint32_t index { 0 }; index < OSSwapBigToHostInt32 (header->nfat_arch); ++index)
        {
            const auto& arch { archs[index] };

            if (static_cast<cpu_type_t> (OSSwapBigToHostInt32 (static_cast<uint32_t> (arch.cputype))) == hostCpuType)
                return getSliceSymbols (data + OSSwapBigToHostInt32 (arch.offset), OSSwapBigToHostInt32 (arch.size));
        }
    }

    return getSliceSymbols (data, image.getSize());
}

static bool isSymbolImage (const juce::File& imageFile)
{
    juce::FileInputStream stream { imageFile };

    const auto magic { static_cast<juce::uint32> (stream.readInt()) };

    return magic == MH_MAGIC_64 or magic == FAT_CIGAM;
}

static const std::map<juce::uint64, jam::String>& getKernelSymbols()
{
    static const auto symbols ([]
    {
        juce::MemoryBlock image;
        getKernelFile().loadFileAsData (image);

        return getSymbols (image);
    }());

    return symbols;
}

static juce::uint64 getKernelTextAddress()
{
    static const auto textAddress { []
    {
        const juce::MemoryMappedFile image { getKernelFile(), juce::MemoryMappedFile::readOnly };
        const auto* textCommand { getCommand (image.getData(), image.getSize(), [] (const load_command* command) { return getTextAddress (command) != 0; }) };

        return textCommand != nullptr ? getTextAddress (textCommand) : juce::uint64 { 0 };
    }() };

    return textAddress;
}

jam::Identifier Symbolizer::getOrCreateUserFrameKey (int processId, juce::uint64 address)
{
    auto [keyEntry, isCreated] = frameKeys[processId].try_emplace (address);
    auto& [keyAddress, frameKey] = *keyEntry;
    proc_regionwithpathinfo region {};

    if (isCreated and proc_pidinfo (processId, PROC_PIDREGIONPATHINFO, address, &region, sizeof (region)) == static_cast<int> (sizeof (region)) and region.prp_vip.vip_path[0] != '\0')
    {
        const juce::File imageFile { juce::String::fromUTF8 (region.prp_vip.vip_path) };
        auto [symbolEntry, isSymbolsCreated] = imageSymbols.try_emplace (jam::String { imageFile.getFullPathName() });
        auto& [imagePath, symbols] = *symbolEntry;
        juce::MemoryBlock image;

        if (isSymbolsCreated and isSymbolImage (imageFile) and imageFile.loadFileAsData (image))
            symbols = getSymbols (image);

        frameKey = getFrameKey (symbols, address - region.prp_prinfo.pri_address, jam::String { imageFile.getFileName() });
    }

    return frameKey;
}
#endif

#if JUCE_LINUX
#include <elf.h>

static constexpr std::string_view rangeSeparator { "-" };

static juce::uint64 getFileOffset (const juce::MemoryBlock& image, juce::uint64 address)
{
    const auto* base { static_cast<const char*> (image.getData()) };
    const auto* header { static_cast<const Elf64_Ehdr*> (image.getData()) };

    for (Elf64_Half index { 0 }; index < header->e_phnum; ++index)
    {
        const void* location { base + header->e_phoff + index * header->e_phentsize };
        const auto* segment { static_cast<const Elf64_Phdr*> (location) };

        if (segment->p_type == PT_LOAD and address >= segment->p_vaddr and address < segment->p_vaddr + segment->p_memsz)
            return address - segment->p_vaddr + segment->p_offset;
    }

    return address;
}

static std::map<juce::uint64, jam::String> getSymbols (const juce::MemoryBlock& image)
{
    std::map<juce::uint64, jam::String> symbols;
    const auto* base { static_cast<const char*> (image.getData()) };
    const auto* header { static_cast<const Elf64_Ehdr*> (image.getData()) };

    if (image.getSize() > sizeof (Elf64_Ehdr) and std::memcmp (header->e_ident, ELFMAG, SELFMAG) == 0 and header->e_ident[EI_CLASS] == ELFCLASS64)
    {
        for (Elf64_Half index { 0 }; index < header->e_shnum; ++index)
        {
            const void* location { base + header->e_shoff + index * header->e_shentsize };
            const auto* section { static_cast<const Elf64_Shdr*> (location) };

            if (section->sh_type == SHT_SYMTAB or section->sh_type == SHT_DYNSYM)
            {
                const void* namesLocation { base + header->e_shoff + section->sh_link * header->e_shentsize };
                const void* entriesLocation { base + section->sh_offset };
                const auto* names { static_cast<const Elf64_Shdr*> (namesLocation) };
                const auto* entries { static_cast<const Elf64_Sym*> (entriesLocation) };

                for (const auto* entry { entries }; entry != entries + section->sh_size / sizeof (Elf64_Sym); ++entry)
                    if (ELF64_ST_TYPE (entry->st_info) == STT_FUNC and entry->st_shndx != SHN_UNDEF)
                        symbols.try_emplace (getFileOffset (image, entry->st_value), jam::String { base + names->sh_offset + entry->st_name });
            }
        }
    }

    return symbols;
}

static bool isSymbolImage (const juce::File& imageFile)
{
    juce::FileInputStream stream { imageFile };
    char magic[SELFMAG] {};

    stream.read (magic, SELFMAG);

    return std::memcmp (magic, ELFMAG, SELFMAG) == 0;
}

static const std::map<juce::uint64, jam::String>& getKernelSymbols()
{
    static const auto symbols ([]
    {
        static constexpr std::string_view kernelSymbolsPath { "/proc/kallsyms" };
        static constexpr std::string_view textTypes { "Tt" };
        static constexpr int addressField { 0 };
        static constexpr int typeField { 1 };
        static constexpr int nameField { 2 };

        std::map<juce::uint64, jam::String> kernelSymbols;

        for (const auto& line : jam::Strings::fromLines (jam::String { juce::File (jam::String { kernelSymbolsPath }.toJuceString()).loadFileAsString() }))
        {
            const auto fields { jam::Strings::fromTokens (line, false) };
            const auto addressView { fields.getView (addressField) };
            juce::uint64 address {};
            std::from_chars (addressView.data(), addressView.data() + addressView.size(), address, jam::Document::hexadecimalRadix);

            if (address != 0 and fields.getView (typeField).find_first_of (textTypes) != std::string_view::npos)
                kernelSymbols.try_emplace (address, fields.at (nameField));
        }

        return kernelSymbols;
    }());

    return symbols;
}

static std::map<juce::uint64, jam::String> getRegions (int processId)
{
    static constexpr std::string_view procPath { "/proc" };
    static constexpr std::string_view mapsName { "maps" };

    std::map<juce::uint64, jam::String> regions;
    const auto mapsFile { juce::File (jam::String { procPath }.toJuceString()).getChildFile (juce::String (processId)).getChildFile (jam::String { mapsName }.toJuceString()) };

    for (const auto& line : jam::Strings::fromLines (jam::String { mapsFile.loadFileAsString() }))
    {
        const auto rangeText { jam::String { line }.upTo (rangeSeparator) };
        const auto rangeView { jam::Strings::getView (rangeText) };
        juce::uint64 startAddress {};
        std::from_chars (rangeView.data(), rangeView.data() + rangeView.size(), startAddress, jam::Document::hexadecimalRadix);
        regions.try_emplace (startAddress, line);
    }

    return regions;
}

static const jam::String& getKernelImageName()
{
    static constexpr std::string_view kernelImageName { "vmlinux" };
    static const jam::String imageName { kernelImageName };

    return imageName;
}

jam::Identifier Symbolizer::getOrCreateUserFrameKey (int processId, juce::uint64 address)
{
    auto [keyEntry, isCreated] = frameKeys[processId].try_emplace (address);
    auto& [keyAddress, frameKey] = *keyEntry;

    if (isCreated)
    {
        auto [regionEntry, isRegionsCreated] = regions.try_emplace (processId);
        auto& [regionProcessId, processRegions] = *regionEntry;

        if (isRegionsCreated)
            processRegions = getRegions (processId);

        const auto region { processRegions.upper_bound (address) };

        if (region != processRegions.begin())
        {
            const auto& [regionStart, regionText] = *std::prev (region);
            frameKey = getOrCreateImageFrameKey (regionText, regionStart, address);
        }
    }

    return frameKey;
}

jam::Identifier Symbolizer::getOrCreateImageFrameKey (std::string_view regionText, juce::uint64 regionStart, juce::uint64 address)
{
    static constexpr int rangeField { 0 };
    static constexpr int offsetField { 2 };
    static constexpr int imagePathField { 5 };
    static constexpr char rootCharacter { '/' };
    static constexpr std::string_view pathSeparator { " " };

    const auto fields { jam::Strings::fromTokens (regionText, false) };
    const auto rangeEndText { jam::String { fields.getView (rangeField) }.from (rangeSeparator) };
    const auto rangeEndView { jam::Strings::getView (rangeEndText) };
    const auto offsetView { fields.getView (offsetField) };
    juce::uint64 regionEnd {};
    juce::uint64 regionOffset {};
    std::from_chars (rangeEndView.data(), rangeEndView.data() + rangeEndView.size(), regionEnd, jam::Document::hexadecimalRadix);
    std::from_chars (offsetView.data(), offsetView.data() + offsetView.size(), regionOffset, jam::Document::hexadecimalRadix);
    jam::Identifier frameKey;

    if (address < regionEnd and not fields.getView (imagePathField).empty() and fields.getView (imagePathField).front() == rootCharacter)
    {
        const juce::File imageFile { fields.joinIntoString (pathSeparator, imagePathField).toJuceString() };
        auto [symbolEntry, isSymbolsCreated] = imageSymbols.try_emplace (jam::String { imageFile.getFullPathName() });
        auto& [imagePath, symbols] = *symbolEntry;
        juce::MemoryBlock image;

        if (isSymbolsCreated and isSymbolImage (imageFile) and imageFile.loadFileAsData (image))
            symbols = getSymbols (image);

        frameKey = getFrameKey (symbols, address - regionStart + regionOffset, jam::String { imageFile.getFileName() });
    }

    return frameKey;
}
#endif

#if JUCE_MAC or JUCE_LINUX
jam::Identifier Symbolizer::getOrCreateKernelFrameKey (juce::uint64 address)
{
    auto [keyEntry, isCreated] = frameKeys[kernelProcessId].try_emplace (address);
    auto& [keyAddress, frameKey] = *keyEntry;

    if (isCreated)
    {
#if JUCE_MAC
        frameKey = getFrameKey (getKernelSymbols(), address - getKernelTextAddress(), getKernelImageName());
#else
        frameKey = getFrameKey (getKernelSymbols(), address, getKernelImageName());
#endif
    }

    return frameKey;
}
#endif

#if JUCE_WINDOWS
#include "generated/Generated.h"
#include <dbghelp.h>
#include <psapi.h>

#pragma comment (lib, "psapi.lib")

juce::Result getResult (const char* name, ULONG status)
{
    if (status == ERROR_SUCCESS)
        return juce::Result::ok();

    return juce::Result::fail ((jam::String { name } + Id::diagnosticSeparator + std::system_category().message (static_cast<int> (status))).toJuceString());
}

static jam::String getDosPath (std::string_view ntPath)
{
    static const auto prefixes ([]
    {
        static constexpr std::string_view deviceNamespace { "??" };
        static constexpr std::string_view systemRootName { "SystemRoot" };

        const jam::String separator { juce::File::getSeparatorString() };
        juce::Array<juce::File> roots;
        jam::HashMap<jam::String, jam::String> drivePrefixes;

        juce::File::findFileSystemRoots (roots);
        drivePrefixes.insert ({ separator + deviceNamespace + separator, jam::String {} });
        drivePrefixes.insert ({ separator + systemRootName + separator, jam::String { juce::File::getSpecialLocation (juce::File::windowsSystemDirectory).getParentDirectory().getFullPathName() } + separator });

        for (const auto& root : roots)
        {
            wchar_t target[MAX_PATH] {};
            const jam::String rootPath { root.getFullPathName() };

            if (QueryDosDeviceW (rootPath.upTo (separator).toJuceString().toWideCharPointer(), target, MAX_PATH) > 0)
                drivePrefixes.insert ({ jam::String { juce::String (target) } + separator, rootPath });
        }

        return drivePrefixes;
    }());

    const jam::String targetPath { ntPath };

    for (const auto& [prefix, replacement] : prefixes)
        if (targetPath.startsWith (prefix)) return replacement + targetPath.substring (prefix.size());

    return targetPath;
}

static jam::Identifier getFrameKey (HANDLE symbolHandle, juce::uint64 address)
{
    juce::MemoryBlock symbolBlock { sizeof (SYMBOL_INFOW) + MAX_SYM_NAME * sizeof (wchar_t), true };
    auto* symbol { static_cast<SYMBOL_INFOW*> (symbolBlock.getData()) };
    IMAGEHLP_MODULEW64 moduleInfo {};
    DWORD64 displacement {};

    symbol->SizeOfStruct = sizeof (SYMBOL_INFOW);
    symbol->MaxNameLen = MAX_SYM_NAME;
    moduleInfo.SizeOfStruct = sizeof (moduleInfo);

    if (SymFromAddrW (symbolHandle, address, &displacement, symbol))
        return getFrameKey (jam::String { juce::String (symbol->Name) });

    if (SymGetModuleInfoW64 (symbolHandle, address, &moduleInfo))
        return getFrameKey (jam::String { juce::File (juce::String (moduleInfo.ImageName)).getFileName() });

    return jam::Identifier();
}

juce::Result Symbolizer::addDrivers()
{
    DWORD neededBytes {};
    EnumDeviceDrivers (nullptr, 0, &neededBytes);

    juce::HeapBlock<LPVOID> bases { neededBytes / sizeof (LPVOID) };
    DWORD returnedBytes {};
    const auto isEnumerated { EnumDeviceDrivers (bases.get(), neededBytes, &returnedBytes) };
    const auto kernelHandle { getOrCreateSymbolHandle (kernelProcessId) };

    if (isEnumerated)
    {
        for (DWORD index { 0 }; index < returnedBytes / sizeof (LPVOID); ++index)
        {
            wchar_t path[MAX_PATH] {};

            [[maybe_unused]] const auto pathLength { GetDeviceDriverFileNameW (bases[index], path, MAX_PATH) };

            jassert (pathLength > 0);

            [[maybe_unused]] const auto loadedBase { SymLoadModuleExW (kernelHandle, nullptr, getDosPath (jam::String { juce::String (path) }).toJuceString().toWideCharPointer(), nullptr, reinterpret_cast<DWORD64> (bases[index]), 0, nullptr, 0) };

            jassert (loadedBase != 0 or GetLastError() == ERROR_SUCCESS);
        }
    }

    return getResult ("EnumDeviceDrivers", isEnumerated ? ERROR_SUCCESS : GetLastError());
}

void Symbolizer::addImage (int processId, juce::uint64 imageBase, juce::uint64 imageSize, std::string_view imagePath)
{
    const auto dosPath { getDosPath (imagePath).toJuceString() };
    [[maybe_unused]] const auto loadedBase { SymLoadModuleExW (getOrCreateSymbolHandle (processId), nullptr, dosPath.toWideCharPointer(), nullptr, imageBase, static_cast<DWORD> (imageSize), nullptr, 0) };

    jassert (loadedBase != 0 or GetLastError() == ERROR_SUCCESS);
}

HANDLE Symbolizer::getOrCreateSymbolHandle (int processId)
{
    const auto symbolHandle { reinterpret_cast<HANDLE> (static_cast<uintptr_t> (processId)) };
    const auto [guardEntry, isCreated] = symbolHandles.try_emplace (processId, [symbolHandle] { SymCleanup (symbolHandle); });

    if (isCreated)
    {
        SymSetOptions (SYMOPT_UNDNAME | SYMOPT_DEFERRED_LOADS);

        [[maybe_unused]] const auto isInitialized { SymInitializeW (symbolHandle, nullptr, FALSE) };

        jassert (isInitialized);
    }

    return symbolHandle;
}

jam::Identifier Symbolizer::getOrCreateFrameKey (int processId, juce::uint64 address)
{
    auto [keyEntry, isCreated] = frameKeys[processId].try_emplace (address);
    auto& [keyAddress, frameKey] = *keyEntry;

    if (isCreated)
        frameKey = getFrameKey (getOrCreateSymbolHandle (processId), address);

    return frameKey;
}
#endif

Symbolizer::Symbolizer() = default;

Symbolizer::~Symbolizer() = default;
