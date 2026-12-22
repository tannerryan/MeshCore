#pragma once

#include <helpers/IdentityStore.h>
#include <helpers/ContactInfo.h>
#include <helpers/ChannelDetails.h>
#include <helpers/CompanionNodePrefs.h>

class DataStoreHost {
public:
  virtual bool onContactLoaded(const ContactInfo& contact, uint16_t slot) =0;
  virtual void onContactRemoved(const uint8_t* key) =0;
  virtual bool getContactForSave(uint32_t idx, ContactInfo& contact) =0;
  virtual bool onChannelLoaded(uint8_t channel_idx, const ChannelDetails& ch) =0;
  virtual bool getChannelForSave(uint8_t channel_idx, ChannelDetails& ch) =0;
};

class ContactJournal {
  static constexpr uint8_t MaxChanges = 32;
  uint8_t keys[MaxChanges][PUB_KEY_SIZE];
  uint8_t count = 0, epoch = 0;
  uint16_t end = 0;
  uint32_t revision = 0;
  bool compact = true;

  int find(const uint8_t* key) const;

public:
  void mark(const uint8_t* key);
  void reset() { count = end = epoch = 0; compact = true; }
  bool load(FILESYSTEM* fs, DataStoreHost* host);
  bool save(FILESYSTEM* fs, DataStoreHost* host, bool (*filter)(const ContactInfo&));
};

class DataStore {
  ContactJournal contacts;
  bool blocked = false;
  FILESYSTEM* _fs;
  FILESYSTEM* _fsExtra;
  mesh::RTCClock* _clock;
  IdentityStore identity_store;

#if defined(NRF52_PLATFORM)
  bool checkAdvBlobFile();
#endif

public:
  DataStore(FILESYSTEM& fs, mesh::RTCClock& clock);
  void begin(FILESYSTEM* extra = nullptr);
  bool formatFileSystem(bool rebuild = false);
  FILESYSTEM* getPrimaryFS() const { return _fs; }
  FILESYSTEM* getSecondaryFS() const { return _fsExtra; }
  bool loadMainIdentity(mesh::LocalIdentity &identity);
  bool saveMainIdentity(const mesh::LocalIdentity &identity);
  bool loadPrefs(NodePrefs& prefs);
  bool savePrefs(NodePrefs& prefs, bool confirm = false);
  void markContact(const uint8_t* key) { contacts.mark(key); }
  void loadContacts(DataStoreHost* host);
  bool saveContacts(DataStoreHost* host, bool (*filter)(const ContactInfo& c) = NULL);
  void loadChannels(DataStoreHost* host);
  bool saveChannels(DataStoreHost* host);
  uint8_t getBlobByKey(const uint8_t key[], int key_len, uint8_t dest_buf[]);
  bool putBlobByKey(const uint8_t key[], int key_len, const uint8_t src_buf[], uint8_t len);
  bool deleteBlobByKey(const uint8_t key[], int key_len);
  File openRead(const char* filename);
  File openRead(FILESYSTEM* fs, const char* filename);
  bool removeFile(const char* filename);
  bool removeFile(FILESYSTEM* fs, const char* filename);
  uint32_t getStorageUsedKb() const;
  uint32_t getStorageTotalKb() const;

private:
  FILESYSTEM* _getContactsChannelsFS() const { if (_fsExtra) return _fsExtra; return _fs;};
};
