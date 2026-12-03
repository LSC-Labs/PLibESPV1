#pragma once
#include <FS.h>
#include <Runtime.h>
#include <StatusHandler.h>
/**
 * FileSystem helper functions
 * 
 * This modules helps you to operate with the Filesystem of the ESP32.
 * To avoid programming against LittleFS or SPIFFS, this module provides
 * simple functions to operate with the filesystem, so you can easily switch 
 * between this systems.
 * 
 * Flash strings:
 *  LittleFS can not read file names stored in flash (F("") macros - exception 3).
 *  All functions offer an overload for F("") file names (and F("") text data for
 *  saveToFile()), which copies the string into RAM before LittleFS is called.
 */
/// @brief Shared filesystem initialization state.
struct LSC_FS {
    /// @brief true once the configured filesystem has been mounted/opened.
    bool isFSInitializedAndOpen = false;
};

/**
 * @brief Filesystem facade used by modules to avoid direct LittleFS/SPIFFS use.
 */
 class CFS : public IStatusHandler {
    protected:
        static LSC_FS m_oFS;
    public:
        /// @brief Create a filesystem helper and initialize the base filesystem if needed.
        CFS();

        /// @brief Return true if the file exists.
        bool    fileExists(const char *pszFileName);
        /// @brief String overload for file existence checks.
        bool    fileExists(String &strFileName);
        /// @brief Delete a file when it exists.
        void    deleteFile(const char *pszFileName);
        /// @brief String overload for deleting a file.
        void    deleteFile(String &strFileName);
        /// @brief Delete all files below the given path.
        void    deleteAllFilesOnPath(const char *pszPath);
        /// @brief Return the file size in bytes, or (size_t)-1 if the file does not exist or cannot be opened.
        size_t  getFileSize(const char *pszFileName);
        /// @brief String overload for file size lookup.
        size_t  getFileSize(String &strFileName);
        /// @brief Return the configured base filesystem object.
        FS      getBaseFS();
    
    
        /// @brief Load a file into an owned zero-terminated buffer.
        size_t  loadFileToBuffer(const char* strFileName, std::unique_ptr<char[]> &pData);
        /// @brief Load a file into a String.
        bool    loadFileToString(const char* strFileName, String &strResult);
        /// @brief Parse JSON content from a file into a JsonNode.
        bool    loadJsonContentFromFile(const char *strFileName,   JsonNode &oDoc);
        /// @brief Serialize and save a JsonNode to a file.
        bool    saveJsonContentToFile(const char* strFileName,     JsonNode &oDoc);

        /// @brief Save a byte array to a file (replaces the file safely via a temporary file).
        /// @param pszFileName File path to write.
        /// @param pData Data to write (may be nullptr if nDataLen is 0 - creates an empty file).
        /// @param nDataLen Number of bytes to write.
        /// @return true when the file was written completely.
        bool    saveToFile(const char *pszFileName, const uint8_t *pData, size_t nDataLen);
        /// @brief Save a zero-terminated text to a file (nullptr creates an empty file).
        bool    saveToFile(const char *pszFileName, const char *pszData);
        /// @brief Save a String to a file.
        bool    saveToFile(const char *pszFileName, const String &strData);
        
        /// @brief Return total bytes of the mounted filesystem.
        size_t  getTotalBytes();
        /// @brief Return used bytes of the mounted filesystem.
        size_t  getUsedBytes();
        /// @brief Write a directory listing into a JSON node.
        bool    getFileList(JsonNode &oDirDoc, const char *pszPath = "/");
        /// @brief Return a directory listing serialized as text.
        String  getFileList(const char* pszPath = "/");

        /// @brief Write filesystem capacity/status into a JSON node.
        void writeStatusTo(JsonNode &oStatus, int nLevel = STATUS_LEVEL_INFO) override;

        /**
         * Overloads for file names (and text) stored in flash - F("") macros.
         * The flash string is copied into RAM, then the RAM version is called.
         */
        bool    fileExists(const __FlashStringHelper *pszFileName);
        void    deleteFile(const __FlashStringHelper *pszFileName);
        void    deleteAllFilesOnPath(const __FlashStringHelper *pszPath);
        size_t  getFileSize(const __FlashStringHelper *pszFileName);
        size_t  loadFileToBuffer(const __FlashStringHelper *pszFileName, std::unique_ptr<char[]> &pData);
        bool    loadFileToString(const __FlashStringHelper *pszFileName, String &strResult);
        bool    loadJsonContentFromFile(const __FlashStringHelper *pszFileName, JsonNode &oDoc);
        bool    saveJsonContentToFile(const __FlashStringHelper *pszFileName, JsonNode &oDoc);
        bool    saveToFile(const __FlashStringHelper *pszFileName, const uint8_t *pData, size_t nDataLen);
        bool    saveToFile(const __FlashStringHelper *pszFileName, const char *pszData);
        bool    saveToFile(const __FlashStringHelper *pszFileName, const String &strData);
        /// @brief Save a text stored in flash (F("")) to a file.
        bool    saveToFile(const char *pszFileName, const __FlashStringHelper *pszData);
        /// @brief Save a text stored in flash (F("")) to a file named by a flash string.
        bool    saveToFile(const __FlashStringHelper *pszFileName, const __FlashStringHelper *pszData);
        bool    getFileList(JsonNode &oDirDoc, const __FlashStringHelper *pszPath);
        String  getFileList(const __FlashStringHelper *pszPath);

 };
