#pragma once
#include <Runtime.h>
#ifdef NATIVE_RUNTIME
    #include <JsonNode.h>

    enum class AsyncMqttClientDisconnectReason {
        TCP_DISCONNECTED,
        MQTT_UNACCEPTABLE_PROTOCOL_VERSION,
        MQTT_IDENTIFIER_REJECTED,
        MQTT_SERVER_UNAVAILABLE,
        MQTT_MALFORMED_CREDENTIALS,
        MQTT_NOT_AUTHORIZED,
        ESP8266_NOT_ENOUGH_SPACE
    };

    struct AsyncMqttClientMessageProperties {};

    class AsyncMqttClient {
        public:
            bool connected() { return(false); }
            void connect() {}
    };
#else
    #include <AsyncMqttClient.h>
#endif
#include <ApplModule.h>
#include <NamedValueTable.h>
#include <SimpleDelay.h>

#include <RingQueue.h>
#ifdef ESP32
    #include <mutex>
#endif

#ifndef MQTT_MAX_RECV_MESSAGE_SIZE
    #define MQTT_MAX_RECV_MESSAGE_SIZE  2048    ///< larger inbound messages are dropped
#endif
#ifndef MQTT_MAX_QUEUED_MESSAGES
    #define MQTT_MAX_QUEUED_MESSAGES    10      ///< inbound messages waiting for dispatch
#endif


#define MQTT_STATE_AVAILABLE       "online"
#define MQTT_STATE_UNAVAILABLE     "offline"

// nClass flag for MSG_MQTT_SEND_JSONSTATE / MSG_MQTT_SEND_TEXTSTATE:
// publish the state as retained message (HA gets the last state after its restart).
#define MQTT_SEND_RETAINED         1
#define MQTT_STATE_BOOTING         "booting"

/// @brief Sub topic of the heartbeat (<prefix>/info) - carries the application status JSON.
extern const char * MQTT_MSG_TOPIC_HEARTBEAT;

class MQTTMessage;
class CMQTTController;


/// @brief Runtime configuration for the MQTT broker connection and topics.
struct MQTTConfig {
    /// @brief true when MQTT should connect/publish.
    bool    isEnabled       = false;
    /// @brief true to generate the publish topic from device data.
    bool    useAutoTopic    = false;
    /// @brief Hostname or IP address of the MQTT broker.
    String  BrokerAddress;
    /// @brief TCP port of the MQTT broker.
    int     BrokerPort = 1883;
    /// @brief MQTT client id used by this device.
    String  ClientID;
    /// @brief MQTT broker username.
    String  UserName;
    /// @brief MQTT broker password.
    String  UserPassword;
    /// @brief Base topic used for device state/command topics.
    String  PublishTopicPrefix;
    /// @brief Heartbeat interval in seconds; 0 disables periodic heartbeat.
    int     PublishInterval = 60;

    /************* Home Assistant Config Area *****************/
    /// @brief true to publish Home Assistant MQTT discovery data.
    bool    useHA             = false;              // Use of Home Asisst
    /// @brief MQTT discovery prefix used by Home Assistant.
    String  HADiscoveryPrefix = "homeassistant";   // Home Assistant Discovery Prefix
    /// @brief Home Assistant availability message for online.
    String  HAOnlineMessage   = "online";           // message when going online
    /// @brief Home Assistant availability message for offline.
    String  HAOfflineMessage  = "offline";          // message when ha is offline

};

/// @brief Runtime status of the MQTT connection.
struct MQTTStatus {
    /// @brief millis() value when connection started.
    unsigned long ConStart      = 0;       // Connection started
    /// @brief millis() value when connection ended.
    unsigned long ConEnd        = 0;       // Connection ended (could be more recent than ConStart)
    /// @brief Last disconnect reason reported by AsyncMqttClient.
    AsyncMqttClientDisconnectReason  DisConReason = AsyncMqttClientDisconnectReason::TCP_DISCONNECTED;
    /// @brief Text representation of the last disconnect reason.
    String                           DisConReasonString;
};

/**
 * Implement if needed
 * 
 */
class IHomeAssistantComponent {
    friend class CMQTTController;
    private:
        CRegistrations m_oHARegistrations;      // MQTT controllers this component is registered in

    public:
        /// @brief Removes this component automatically from all MQTT controllers.
        virtual ~IHomeAssistantComponent() { m_oHARegistrations.releaseAll(this); }

        /**
         * insert your component registration data of HA AutoDiscovery (device).
         * When called, the component area is already created and you can insert your component data here.
         * ToDo: If your component has a discovery information, create a json object with the component name and insert
         *        the discovery information there. 
         * @see https://www.home-assistant.io/integrations/mqtt/#mqtt-discovery
         * 
         * This function enables you to access the full device discovery information and the active message broker controller.
         * Use the Message Broker controller to get further information like the command topic path...
         * @param pszComponentName Name of the component - same as registering this interface
         * @param oComponentArea JSON object representing the component area "cmps" in the HA discovery information. Insert your component information here.
         * @param pController Pointer to the MQTT controller
         */
        virtual void insertComponentDiscovery(const char * pszComponentName, JsonNode & oComponentArea, CMQTTController * pController) = 0;
};



/**
 * @brief MQTT message broker module with heartbeat and HA discovery support.
 *
 * Threading: the AsyncMqttClient callbacks (connect, disconnect, message) run
 * in the async TCP context (AsyncTCP task on ESP32, SYS context on ESP8266).
 * They only store data/flags; events, logging and publishing of discovery data
 * are done in dispatch() (application loop).
 */
class CMQTTController : public AsyncMqttClient, public ApplModule, public IRegistry {
    private:
        size_t m_nMessageBufferSize          = 0;
        char * m_pszMessageBuffer            = nullptr;
        char * m_pszPublishStateTopic        = nullptr;
        char * m_pszDeviceCommandTopics      = nullptr;
        char * m_pszPublishAvailabilityTopic = nullptr;

        // AsyncMqttClient stores only the pointers of server/credentials/client id -
        // keep own copies, so changing Config at runtime cannot leave dangling pointers.
        char * m_pszHost       = nullptr;
        char * m_pszUser       = nullptr;
        char * m_pszPassword   = nullptr;
        char * m_pszClientId   = nullptr;
        bool   m_bSetupDone    = false;

        CSimpleDelay  m_oHeartBeatDelay;           // interval of the heartbeat (expired = send now)
        bool          m_bDiscoveryPending = false;  // discovery could not be published - retry
        CSimpleDelay  m_oDiscoveryRetryDelay;      // delay between discovery publish attempts

        // Set in the async callbacks, processed in dispatch()
        volatile bool m_bEvtConnected     = false;
        volatile bool m_bEvtDisconnected  = false;
        volatile bool m_bSessionPresent   = false;
        volatile int  m_nDisconnectReason = 0;

        #ifdef ESP32
            std::mutex m_oQueueLock;               // message queue: filled async, drained in loop
        #endif
        // FiFo queue with Message pointer - fixed ring buffer (std::queue allocates ~560 bytes heap when empty)
        CRingQueue<MQTTMessage *, MQTT_MAX_QUEUED_MESSAGES> m_tMessageQeue;
        CNamedValueTable<IHomeAssistantComponent *> m_tComponentHandlerByName;
        CSimpleDelay m_oTryConnectDelay;


    public:
        /// @brief MQTT connection and topic configuration.
        MQTTConfig Config;
        /// @brief Current MQTT connection status.
        MQTTStatus Status;

        /// @brief Create the MQTT controller with default config/status.
        CMQTTController();
        /// @brief Release owned topic/message buffers.
        ~CMQTTController();
        
        /// @brief Configure server, callbacks, last will and start connecting.
        /// @param nPublishInterval Heartbeat interval in seconds; < 0 keeps the configured value.
        void setup(int nPublishInterval = -1);
        /// @brief Read MQTT configuration from a JSON node.
        void readConfigFrom(JsonNode &oCfg) override;
        /// @brief Write MQTT configuration into a JSON node.
        void writeConfigTo( JsonNode &oCfg, bool bHideCritical) override;
        /// @brief Write MQTT connection status into a JSON node.
        void writeStatusTo( JsonNode &oCfg, int nLevel) override;
        /// @brief React to application/network lifecycle events.
        int  receiveEvent(const void * pSender, int nMsg, const void * pMessage, int nClass) override;
        /// @brief Dispatch queued MQTT messages and heartbeat work.
        void dispatch() override;

        /// @brief Return true if MQTT is enabled and has enough config to connect.
        bool enableConnection();
        
        /// @brief Return true if the topic belongs to this device topic prefix.
        bool isDeviceTopic(const char *pszTopic);
        /// @brief Return true if the topic is a command topic for this device.
        bool isDeviceCommandTopic(const char *pszTopic);

        /// @brief Return the base topic path used for device commands.
        const char * getDeviceCommandBaseTopicPath();
        
        /// @brief Publish the current device state from a JSON node.
        void publishDeviceState(JsonNode & oStateData, bool bRetain = false);
        /// @brief Publish the current device state from serialized JSON/text.
        void publishDeviceState(const char * pszStateData, bool bRetain = false);
        /// @brief Publish a JSON node below the device topic prefix.
        void publishDeviceTopic(String strTopic,      JsonNode     &oDataNode,   int nQOS = 0, bool bRetain = false);
        /// @brief Publish a JSON node below the device topic prefix.
        void publishDeviceTopic(const char *pszTopic, JsonNode     &oDataNode,   int nQOS = 0, bool bRetain = false);
        /// @brief Publish text below the device topic prefix.
        void publishDeviceTopic(const char *pszTopic, const char   *pszData,     int nQOS = 0, bool bRetain = false);
        /// @brief Publish availability/heartbeat messages when due or forced.
        virtual void publishHeartBeat(bool bForceSend = false);
    protected:
        /// @brief AsyncMqttClient connect callback.
        void onMqttConnect(bool sessionPresent);
        /// @brief AsyncMqttClient disconnect callback.
        void onMqttDisconnect(AsyncMqttClientDisconnectReason reason);
        /// @brief AsyncMqttClient message callback.
        void onMqttMessage(char *topic, char *payload, AsyncMqttClientMessageProperties properties, size_t len, size_t index, size_t total);
    private:
        /// @brief Handle connect/disconnect flags of the async callbacks in the loop.
        void processConnectionEvents();
        /// @brief Text of a disconnect reason.
        static const char * getDisconnectReasonText(AsyncMqttClientDisconnectReason eReason);

    /******************************* Home Assistant Section *********************************/
    protected:
        char * m_pszHomeAssistantStatusTopic = nullptr;
        /// @brief Publish Home Assistant discovery information for registered components.
        void publishHomeAssistantDiscovery();      
    
    public:
        /// @brief Register a component handler for Home Assistant discovery.
        void registerHomeAssistantComponent(const char * pszName, IHomeAssistantComponent * pHandler);
        /// @brief Remove a component handler (all names).
        void unregisterHomeAssistantComponent(IHomeAssistantComponent * pHandler);
        /// @brief IRegistry - a registered component is being destroyed.
        void forgetRegisteredObject(const void *pObject) override;
};


/// @brief Owns one received MQTT topic/payload pair until dispatch.
class MQTTMessage {
    public:

    /// @brief Controller used for topic helper checks; may be nullptr in tests.
    CMQTTController  * pController;
    /// @brief Received message payload from the message broker.
    char * Message;
    /// @brief Topic that carried the received message.
    char * Topic;

    char * DeviceCmdTopic; // Command topic for this device, if the message is a command topic.

    /// @brief Copy topic and payload into an owned message object.
    /// @param pszAdoptMessage optional: malloc'ed payload, that is taken over (not copied) -
    ///        saves a second copy of the payload in the heap. pszMessage is ignored then.
    MQTTMessage(const char * pszTopic, const char *pszMessage, CMQTTController * pController = nullptr,
                char *pszAdoptMessage = nullptr) : pController(pController) {
        Topic = strdup(pszTopic ? pszTopic : "");
        Message = pszAdoptMessage ? pszAdoptMessage : strdup(pszMessage ? pszMessage : "");
        if(isDeviceCommandTopic()) {
            // Skip the command topic prefix and the following slash
            // (plain pointer arithmetic - works with Arduino String and std::string runtimes)
            size_t nTopicLength = pszTopic ? strlen(pszTopic) : 0;
            size_t nSkip = pController ? strlen(pController->getDeviceCommandBaseTopicPath()) + 1 : 0;
            if(nSkip > nTopicLength) nSkip = nTopicLength;
            DeviceCmdTopic = strdup(pszTopic ? pszTopic + nSkip : "");
        } else {
            DeviceCmdTopic = nullptr;
        }
    }

    /// @brief Release copied topic and payload strings.
    ~MQTTMessage() {
        if(Message)        free(Message);
        if(Topic)          free(Topic);
        if(DeviceCmdTopic) free(DeviceCmdTopic);
    }
    MQTTMessage(const MQTTMessage &) = delete;
    MQTTMessage & operator=(const MQTTMessage &) = delete;

    /// @brief Return true if this message topic belongs to the device prefix.
    bool isDeviceTopic() {
        return pController ? pController->isDeviceTopic(Topic) : false;
    }
    /// @brief Return true if this message topic is a command topic.
    bool isDeviceCommandTopic() {
        return pController ? pController->isDeviceCommandTopic(Topic) : false;
    }
};

#ifdef NATIVE_RUNTIME
inline bool CMQTTController::isDeviceTopic(const char *pszTopic) {
    bool bIsDeviceTopic = false;
    if(pszTopic) {
        size_t nPublishTopicLength = Config.PublishTopicPrefix.length();
        if(strlen(pszTopic) > nPublishTopicLength && pszTopic[nPublishTopicLength] == '/') {
            String strTopicPrefix(pszTopic,nPublishTopicLength);
            bIsDeviceTopic = LSC::stricmp(strTopicPrefix.c_str(),Config.PublishTopicPrefix.c_str()) == 0;
        }
    }
    return(bIsDeviceTopic);
}

inline bool CMQTTController::isDeviceCommandTopic(const char *pszTopic) {
    bool bIsCommandTopic = false;
    if(isDeviceTopic(pszTopic)) {
        size_t nPublishTopicLength = Config.PublishTopicPrefix.length();
        bIsCommandTopic = LSC::stricmp(&pszTopic[nPublishTopicLength],"/cmd") == 0 ||
                          strncmp(&pszTopic[nPublishTopicLength],"/cmd/",5) == 0;
    }
    return(bIsCommandTopic);
}

inline const char * CMQTTController::getDeviceCommandBaseTopicPath() {
    if(m_pszDeviceCommandTopics == nullptr) {
        m_pszDeviceCommandTopics = strdup((Config.PublishTopicPrefix + "/cmd").c_str());
    }
    return(m_pszDeviceCommandTopics);
}
#endif
