//========= Copyright � 1996-2005, Valve Corporation, All rights reserved. ============//
//
// Purpose:
//
// $NoKeywords: $
//=============================================================================//

#include "mathlib/icekey.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <dirent.h>
#include <errno.h>
#include <sys/stat.h>
#endif

namespace
{
    enum TokenType
    {
        TOKEN_VALUE,
        TOKEN_OPEN,
        TOKEN_CLOSE
    };

    struct KeyValuesToken
    {
        TokenType type;
        std::string value;
        int line;
    };

    struct GameEncryptionKey
    {
        const char *game;
        const unsigned char *key;
    };

    static const unsigned char g_left4deadKey[8] = { 'z', 'p', '1', '4', 'H', 'i', '(', ']' };
    static const unsigned char g_portal2Key[8] = { 'U', 'r', 'E', '6', '6', '!', 'A', 'p' };
    static const unsigned char g_infestedKey[8] = { 's', 'W', '9', '.', 'J', 'u', 'p', 'P' };
    static const unsigned char g_ep2Key[8] = { 'X', 'x', '8', '1', 'u', 'B', 'l', ')' };
    static const unsigned char g_tfKey[8] = { 'E', '2', 'N', 'c', 'U', 'k', 'G', '2' };
    static const unsigned char g_nimbusKey[8] = { 'E', '2', 'N', 'c', 'U', 'k', 'G', '2' };
    static const unsigned char g_dotaKey[8] = { 'd', 'A', 'I', 't', '1', 'I', 'L', '!' };

    static const GameEncryptionKey g_gameKeys[] =
    {
        { "left4dead", g_left4deadKey },
        { "portal2", g_portal2Key },
        { "infested", g_infestedKey },
        { "ep2", g_ep2Key },
        { "tf", g_tfKey },
        { "nimbus", g_nimbusKey },
        { "dota", g_dotaKey }
    };

    std::string NumberToString(int value)
    {
        char buffer[32];
        std::sprintf(buffer, "%d", value);
        return buffer;
    }

    bool EqualsIgnoreCase(const std::string &left, const char *right)
    {
        if (!right || left.size() != std::strlen(right))
        {
            return false;
        }

        for (std::size_t i = 0; i < left.size(); ++i)
        {
            const unsigned char a = static_cast<unsigned char>(left[i]);
            const unsigned char b = static_cast<unsigned char>(right[i]);

            if (std::tolower(a) != std::tolower(b))
            {
                return false;
            }
        }

        return true;
    }

    const unsigned char *FindEncryptionKey(const std::string &game)
    {
        for (std::size_t i = 0; i < sizeof(g_gameKeys) / sizeof(g_gameKeys[0]); ++i)
        {
            if (EqualsIgnoreCase(game, g_gameKeys[i].game))
            {
                return g_gameKeys[i].key;
            }
        }

        return NULL;
    }

    bool ReadFile(const std::string &path, std::vector<unsigned char> &contents, std::string &error)
    {
        std::ifstream file(path.c_str(), std::ios::in | std::ios::binary);
        if (!file)
        {
            error = "could not open input file: " + path;
            return false;
        }

        contents.clear();
        char value = 0;
        while (file.get(value))
        {
            contents.push_back(static_cast<unsigned char>(value));
        }

        if (!file.eof())
        {
            error = "failed while reading input file: " + path;
            return false;
        }

        return true;
    }

    bool WriteFileAtomically(const std::string &path, const std::vector<unsigned char> &contents, std::string &error)
    {
        const std::string temporaryPath = path + ".tmp";
        FILE *file = std::fopen(temporaryPath.c_str(), "wb");
        if (!file)
        {
            error = "could not create output file: " + temporaryPath;
            return false;
        }

        bool writeSucceeded = true;
        if (!contents.empty())
        {
            writeSucceeded = std::fwrite(&contents[0], 1, contents.size(), file) == contents.size();
        }

        if (std::fflush(file) != 0)
        {
            writeSucceeded = false;
        }

        if (std::fclose(file) != 0)
        {
            writeSucceeded = false;
        }

        if (!writeSucceeded)
        {
            std::remove(temporaryPath.c_str());
            error = "failed while writing output file: " + temporaryPath;
            return false;
        }

#if defined(_WIN32)
        if (!MoveFileExA(temporaryPath.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
        {
            std::remove(temporaryPath.c_str());
            error = "could not replace output file: " + path;
            return false;
        }
#else
        if (std::rename(temporaryPath.c_str(), path.c_str()) != 0)
        {
            std::remove(temporaryPath.c_str());
            error = "could not replace output file: " + path;
            return false;
        }
#endif

        return true;
    }

    bool TransformICE(
        const std::vector<unsigned char> &input,
        std::vector<unsigned char> &output,
        const unsigned char *key,
        bool encode)
    {
        if (!key)
        {
            return false;
        }

        output = input;

        IceKey ice(0);
        ice.set(key);

        const std::size_t blockSize = static_cast<std::size_t>(ice.blockSize());
        unsigned char inputBlock[8];
        unsigned char outputBlock[8];

        for (std::size_t offset = 0; offset + blockSize <= input.size(); offset += blockSize)
        {
            std::memcpy(inputBlock, &input[offset], blockSize);

            if (encode)
            {
                ice.encrypt(inputBlock, outputBlock);
            }
            else
            {
                ice.decrypt(inputBlock, outputBlock);
            }

            std::memcpy(&output[offset], outputBlock, blockSize);
        }

        // do not add padding or transform the final 1-7 bytes.
        return true;
    }

    bool IsConditionalToken(const std::string &value)
    {
        return value.size() >= 2 && value[0] == '[' && value[value.size() - 1] == ']';
    }

    bool TokenizeKeyValues(
        const std::string &text,
        std::vector<KeyValuesToken> &tokens,
        std::string &error)
    {
        tokens.clear();

        std::size_t offset = 0;
        int line = 1;

        if (text.size() >= 3 &&
            static_cast<unsigned char>(text[0]) == 0xef &&
            static_cast<unsigned char>(text[1]) == 0xbb &&
            static_cast<unsigned char>(text[2]) == 0xbf)
        {
            offset = 3;
        }

        while (offset < text.size())
        {
            const char current = text[offset];

            if (current == '\0')
            {
                error = "KeyValues text contains an embedded NUL byte";
                return false;
            }

            if (current == '\n')
            {
                ++line;
                ++offset;
                continue;
            }

            if (std::isspace(static_cast<unsigned char>(current)))
            {
                ++offset;
                continue;
            }

            if (current == '/' && offset + 1 < text.size() && text[offset + 1] == '/')
            {
                while (offset < text.size() && text[offset] != '\n')
                {
                    ++offset;
                }
                continue;
            }

            KeyValuesToken token;
            token.line = line;
            token.value.clear();

            if (current == '{' || current == '}')
            {
                token.type = current == '{' ? TOKEN_OPEN : TOKEN_CLOSE;
                tokens.push_back(token);
                ++offset;
                continue;
            }

            if (current == '"')
            {
                token.type = TOKEN_VALUE;
                ++offset;
                bool closedQuote = false;

                while (offset < text.size())
                {
                    const char quoted = text[offset++];

                    if (quoted == '"')
                    {
                        closedQuote = true;
                        break;
                    }

                    if (quoted == '\0')
                    {
                        error = "KeyValues text contains an embedded NUL byte";
                        return false;
                    }

                    if (quoted == '\\')
                    {
                        if (offset >= text.size())
                        {
                            error = "unterminated escape sequence on line " + NumberToString(line);
                            return false;
                        }

                        const char escaped = text[offset++];
                        if (escaped == '\n')
                        {
                            ++line;
                        }
                        token.value.push_back(escaped);
                        continue;
                    }

                    if (quoted == '\n')
                    {
                        ++line;
                    }

                    token.value.push_back(quoted);
                }

                if (!closedQuote)
                {
                    error = "unterminated quoted token on line " + NumberToString(token.line);
                    return false;
                }

                tokens.push_back(token);
                continue;
            }

            token.type = TOKEN_VALUE;
            while (offset < text.size())
            {
                const char value = text[offset];

                if (value == '\0')
                {
                    error = "KeyValues text contains an embedded NUL byte";
                    return false;
                }

                if (std::isspace(static_cast<unsigned char>(value)) || value == '{' || value == '}')
                {
                    break;
                }

                if (value == '/' && offset + 1 < text.size() && text[offset + 1] == '/')
                {
                    break;
                }

                token.value.push_back(value);
                ++offset;
            }

            if (token.value.empty())
            {
                error = "invalid token on line " + NumberToString(line);
                return false;
            }

            tokens.push_back(token);
        }

        return true;
    }

    bool ParseKeyValuesEntries(
        const std::vector<KeyValuesToken> &tokens,
        std::size_t &index,
        std::string &error)
    {
        while (index < tokens.size())
        {
            if (tokens[index].type == TOKEN_CLOSE)
            {
                ++index;
                return true;
            }

            if (tokens[index].type != TOKEN_VALUE)
            {
                error = "expected a KeyValues key on line " + NumberToString(tokens[index].line);
                return false;
            }

            const int keyLine = tokens[index].line;
            ++index;

            if (index >= tokens.size())
            {
                error = "missing value or block for key on line " + NumberToString(keyLine);
                return false;
            }

            // KeyValues supports conditional subkeys, for example:
            // "platform_settings" [$WIN32] { ... }
            if (tokens[index].type == TOKEN_VALUE && IsConditionalToken(tokens[index].value))
            {
                ++index;
                if (index >= tokens.size() || tokens[index].type != TOKEN_OPEN)
                {
                    error = "expected a conditional subkey block after line " + NumberToString(keyLine);
                    return false;
                }

                ++index;
                if (!ParseKeyValuesEntries(tokens, index, error))
                {
                    return false;
                }

                continue;
            }

            if (tokens[index].type == TOKEN_OPEN)
            {
                ++index;
                if (!ParseKeyValuesEntries(tokens, index, error))
                {
                    return false;
                }

                continue;
            }

            if (tokens[index].type == TOKEN_VALUE)
            {
                ++index;
                continue;
            }

            error = "missing value or block for key on line " + NumberToString(keyLine);
            return false;
        }

        error = "missing closing brace at end of KeyValues block";
        return false;
    }

    bool ValidateKeyValuesText(const std::string &text, std::string &error)
    {
        std::vector<KeyValuesToken> tokens;
        if (!TokenizeKeyValues(text, tokens, error))
        {
            return false;
        }

        if (tokens.empty())
        {
            error = "KeyValues file is empty";
            return false;
        }

        std::size_t index = 0;
        int rootCount = 0;

        while (index < tokens.size())
        {
            if (tokens[index].type != TOKEN_VALUE)
            {
                error = "expected a top-level KeyValues name on line " + NumberToString(tokens[index].line);
                return false;
            }

            const int rootLine = tokens[index].line;
            ++index;

            if (index >= tokens.size() || tokens[index].type != TOKEN_OPEN)
            {
                error = "expected '{' after top-level name on line " + NumberToString(rootLine);
                return false;
            }

            ++index;
            if (!ParseKeyValuesEntries(tokens, index, error))
            {
                return false;
            }

            ++rootCount;
        }

        return rootCount > 0;
    }

    bool EncodeFile(
        const std::string &inputPath,
        const std::string &outputPath,
        const unsigned char *key,
        std::string &error)
    {
        std::vector<unsigned char> plaintext;
        if (!ReadFile(inputPath, plaintext, error))
        {
            return false;
        }

        const std::string text(plaintext.begin(), plaintext.end());
        if (!ValidateKeyValuesText(text, error))
        {
            error = "invalid KeyValues source '" + inputPath + "': " + error;
            return false;
        }

        std::vector<unsigned char> encrypted;
        if (!TransformICE(plaintext, encrypted, key, true))
        {
            error = "ICE encryption failed";
            return false;
        }

        std::vector<unsigned char> roundTrip;
        if (!TransformICE(encrypted, roundTrip, key, false) || roundTrip != plaintext)
        {
            error = "ICE round-trip validation failed; output was not written";
            return false;
        }

        return WriteFileAtomically(outputPath, encrypted, error);
    }

    bool DecodeFile(
        const std::string &inputPath,
        const std::string &outputPath,
        const unsigned char *key,
        std::string &error)
    {
        std::vector<unsigned char> encrypted;
        if (!ReadFile(inputPath, encrypted, error))
        {
            return false;
        }

        std::vector<unsigned char> plaintext;
        if (!TransformICE(encrypted, plaintext, key, false))
        {
            error = "ICE decryption failed";
            return false;
        }

        return WriteFileAtomically(outputPath, plaintext, error);
    }

    bool VerifyFile(
        const std::string &inputPath,
        const unsigned char *key,
        std::string &error)
    {
        std::vector<unsigned char> encrypted;
        if (!ReadFile(inputPath, encrypted, error))
        {
            return false;
        }

        std::vector<unsigned char> plaintext;
        if (!TransformICE(encrypted, plaintext, key, false))
        {
            error = "ICE decryption failed";
            return false;
        }

        const std::string text(plaintext.begin(), plaintext.end());
        if (!ValidateKeyValuesText(text, error))
        {
            error = "decrypted data is not valid KeyValues: " + error;
            return false;
        }

        std::vector<unsigned char> encryptedAgain;
        std::vector<unsigned char> roundTrip;
        if (!TransformICE(plaintext, encryptedAgain, key, true) ||
            !TransformICE(encryptedAgain, roundTrip, key, false) ||
            encryptedAgain != encrypted ||
            roundTrip != plaintext)
        {
            error = "ICE round-trip does not reproduce the original EKV bytes";
            return false;
        }

        return true;
    }

    bool EndsWithIgnoreCase(const std::string &value, const char *suffix)
    {
        const std::size_t suffixLength = std::strlen(suffix);
        if (value.size() < suffixLength)
        {
            return false;
        }

        const std::string tail = value.substr(value.size() - suffixLength);
        return EqualsIgnoreCase(tail, suffix);
    }

    std::string JoinPath(const std::string &directory, const std::string &name)
    {
        if (directory.empty())
        {
            return name;
        }

        const char last = directory[directory.size() - 1];
        if (last == '/' || last == '\\')
        {
            return directory + name;
        }

#if defined(_WIN32)
        return directory + "\\" + name;
#else
        return directory + "/" + name;
#endif
    }

    std::string ReplaceExtension(const std::string &filename, const char *extension)
    {
        const std::size_t slash = filename.find_last_of("/\\");
        const std::size_t dot = filename.find_last_of('.');
        if (dot != std::string::npos && (slash == std::string::npos || dot > slash))
        {
            return filename.substr(0, dot) + extension;
        }

        return filename + extension;
    }

    bool EnsureDirectory(const std::string &path, std::string &error)
    {
#if defined(_WIN32)
        if (CreateDirectoryA(path.c_str(), NULL))
        {
            return true;
        }

        if (GetLastError() == ERROR_ALREADY_EXISTS)
        {
            const DWORD attributes = GetFileAttributesA(path.c_str());
            if (attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY))
            {
                return true;
            }
        }
#else
        if (mkdir(path.c_str(), 0775) == 0)
        {
            return true;
        }

        if (errno == EEXIST)
        {
            struct stat status;
            if (stat(path.c_str(), &status) == 0 && S_ISDIR(status.st_mode))
            {
                return true;
            }
        }
#endif

        error = "could not create output directory: " + path;
        return false;
    }

    bool EnumerateFiles(
        const std::string &directory,
        const char *extension,
        std::vector<std::string> &files,
        std::string &error)
    {
        files.clear();

#if defined(_WIN32)
        WIN32_FIND_DATAA findData;
        const std::string searchPath = JoinPath(directory, "*");
        HANDLE search = FindFirstFileA(searchPath.c_str(), &findData);
        if (search == INVALID_HANDLE_VALUE)
        {
            error = "could not enumerate input directory: " + directory;
            return false;
        }

        do
        {
            if ((findData.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) == 0 &&
                EndsWithIgnoreCase(findData.cFileName, extension))
            {
                files.push_back(findData.cFileName);
            }
        } while (FindNextFileA(search, &findData));

        FindClose(search);
#else
        DIR *directoryHandle = opendir(directory.c_str());
        if (!directoryHandle)
        {
            error = "could not enumerate input directory: " + directory;
            return false;
        }

        struct dirent *entry = NULL;
        while ((entry = readdir(directoryHandle)) != NULL)
        {
            const std::string name(entry->d_name);
            if (!EndsWithIgnoreCase(name, extension))
            {
                continue;
            }

            struct stat status;
            const std::string fullPath = JoinPath(directory, name);
            if (stat(fullPath.c_str(), &status) == 0 && S_ISREG(status.st_mode))
            {
                files.push_back(name);
            }
        }

        closedir(directoryHandle);
#endif

        std::sort(files.begin(), files.end());
        return true;
    }

    bool BatchProcess(
        bool encode,
        const std::string &inputDirectory,
        const std::string &outputDirectory,
        const unsigned char *key)
    {
        std::string error;
        if (!EnsureDirectory(outputDirectory, error))
        {
            std::cerr << "error: " << error << std::endl;
            return false;
        }

        std::vector<std::string> files;
        const char *sourceExtension = encode ? ".kv" : ".ekv";
        const char *destinationExtension = encode ? ".ekv" : ".kv";

        if (!EnumerateFiles(inputDirectory, sourceExtension, files, error))
        {
            std::cerr << "error: " << error << std::endl;
            return false;
        }

        if (files.empty())
        {
            std::cerr << "error: no " << sourceExtension
                      << " files found in " << inputDirectory << std::endl;
            return false;
        }

        int failed = 0;
        for (std::size_t i = 0; i < files.size(); ++i)
        {
            const std::string inputPath = JoinPath(inputDirectory, files[i]);
            const std::string outputName = ReplaceExtension(files[i], destinationExtension);
            const std::string outputPath = JoinPath(outputDirectory, outputName);

            error.clear();
            const bool succeeded = encode
                ? EncodeFile(inputPath, outputPath, key, error)
                : DecodeFile(inputPath, outputPath, key, error);

            if (succeeded)
            {
                std::cout << (encode ? "encoded: " : "decoded: ") << files[i] << std::endl;
            }
            else
            {
                ++failed;
                std::cerr << "failed: " << inputPath << ": " << error << std::endl;
            }
        }

        std::cout << "processed " << files.size() << " file(s), "
                  << failed << " failure(s)" << std::endl;

        return failed == 0;
    }

    void PrintUsage(const char *program)
    {
        std::cout
            << "EKV compiler - ICE-encrypted KeyValues utility\n\n"
            << "Usage:\n"
            << "  " << program << " encode [--game NAME] <input.kv> <output.ekv>\n"
            << "  " << program << " decode [--game NAME] <input.ekv> <output.kv>\n"
            << "  " << program << " verify [--game NAME] <input.ekv>\n"
            << "  " << program << " batch-encode [--game NAME] <input-dir> <output-dir>\n"
            << "  " << program << " batch-decode [--game NAME] <input-dir> <output-dir>\n\n"
            << "The default game is infested. Supported keys: left4dead, portal2,\n"
            << "infested, ep2, tf, nimbus and dota.\n\n"
            << "Batch commands process files in the specified directory (not recursively).\n"
            << "Only complete 8-byte blocks are ICE-transformed; a trailing partial\n"
            << "block is left unchanged to match the engine's DecodeICE() routine.\n";
    }
}

int main(int argc, char **argv)
{
    if (argc < 2)
    {
        PrintUsage(argv[0]);
        return 1;
    }

    const std::string command(argv[1]);
    std::string game = "infested";
    std::vector<std::string> arguments;

    for (int i = 2; i < argc; ++i)
    {
        const std::string argument(argv[i]);

        if (argument == "--help" || argument == "-h")
        {
            PrintUsage(argv[0]);
            return 0;
        }

        if (argument == "--game" || argument == "-game")
        {
            if (i + 1 >= argc)
            {
                std::cerr << "error: --game requires a game name" << std::endl;
                return 2;
            }

            game = argv[++i];
            continue;
        }

        arguments.push_back(argument);
    }

    const unsigned char *key = FindEncryptionKey(game);
    if (!key)
    {
        std::cerr << "error: unsupported game key '" << game
                  << "'. Refusing to use the engine's fallback key." << std::endl;
        return 2;
    }

    std::string error;
    bool succeeded = false;

    if (command == "encode" && arguments.size() == 2)
    {
        succeeded = EncodeFile(arguments[0], arguments[1], key, error);
        if (succeeded)
        {
            std::cout << "encoded " << arguments[0] << " -> " << arguments[1] << std::endl;
        }
    }
    else if (command == "decode" && arguments.size() == 2)
    {
        succeeded = DecodeFile(arguments[0], arguments[1], key, error);
        if (succeeded)
        {
            std::cout << "decoded " << arguments[0] << " -> " << arguments[1] << std::endl;
        }
    }
    else if (command == "verify" && arguments.size() == 1)
    {
        succeeded = VerifyFile(arguments[0], key, error);
        if (succeeded)
        {
            std::cout << "verified: " << arguments[0] << std::endl;
        }
    }
    else if (command == "batch-encode" && arguments.size() == 2)
    {
        succeeded = BatchProcess(true, arguments[0], arguments[1], key);
    }
    else if (command == "batch-decode" && arguments.size() == 2)
    {
        succeeded = BatchProcess(false, arguments[0], arguments[1], key);
    }
    else
    {
        PrintUsage(argv[0]);
        return 2;
    }

    if (!succeeded && !error.empty())
    {
        std::cerr << "error: " << error << std::endl;
    }

    return succeeded ? 0 : 1;
}
