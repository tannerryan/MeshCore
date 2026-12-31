#pragma once

#include <helpers/IdentityStore.h>
#include <helpers/ContactInfo.h>
#include <helpers/ChannelDetails.h>
#include <helpers/CompanionNodePrefs.h>

/// Callbacks that transfer contacts and channels between storage and the mesh.
class DataStoreHost {
public:
  /// Restore a contact at its saved slot and report whether it fits.
  virtual bool onContactLoaded(const ContactInfo& contact, uint16_t slot) =0;
  /// Remove a contact by its full public key.
  virtual void onContactRemoved(const uint8_t* key) =0;
  /// Read a contact by index and return false at the end of the list.
  virtual bool getContactForSave(uint32_t idx, ContactInfo& contact) =0;
  /// Restore a channel at its persisted index.
  virtual bool onChannelLoaded(uint8_t channel_idx, const ChannelDetails& ch) =0;
  /// Read a channel by index and return false after the final slot.
  virtual bool getChannelForSave(uint8_t channel_idx, ChannelDetails& ch) =0;
};

/// Verified contact checkpoint with bounded append-only changes.
class ContactJournal {
  static constexpr uint8_t MaxChanges = 32;
  uint8_t keys[MaxChanges][PUB_KEY_SIZE];
  uint8_t count = 0, epoch = 0;
  uint16_t end = 0;
  uint32_t revision = 0;
  bool compact = true;
  bool blocked = false;
#ifndef NRF52_PLATFORM
  int32_t checkpointSize = -1;
#endif

  /// Find a pending contact key, or return minus one.
  int find(const uint8_t* key) const;
  /// Validate the active generation before restoring contacts.
  bool loadVerified(FILESYSTEM* fs, DataStoreHost* host);

public:
  /// Queue a changed full public key for the next contact save.
  void mark(const uint8_t* key);
  /// Discard in-memory journal tracking after an explicit storage reset.
  void reset() {
    count = end = epoch = 0;
    compact = true;
    blocked = false;
#ifndef NRF52_PLATFORM
    checkpointSize = -1;
#endif
  }
  /// Restore a verified contact checkpoint and its complete journal batches.
  bool load(FILESYSTEM* fs, DataStoreHost* host);
  /// Write and verify pending contacts, compacting when the journal is full.
  bool save(FILESYSTEM* fs, DataStoreHost* host, bool (*filter)(const ContactInfo&));
};

/// Persistent identity, preferences, contacts, channels and advert storage.
class DataStore {
  ContactJournal contacts;
  bool blocked = false;
  FILESYSTEM* _fs;
  FILESYSTEM* _fsExtra;
  mesh::RTCClock* _clock;
  IdentityStore identity_store;

#if defined(NRF52_PLATFORM)
  /// Create the fixed-size M1 advert cache if it is missing.
  bool checkAdvBlobFile();
#endif

public:
  /// Bind the primary filesystem and mesh clock.
  DataStore(FILESYSTEM& fs, mesh::RTCClock& clock);
  /// Set the optional secondary filesystem and initialize advert storage.
  void begin(FILESYSTEM* extra = nullptr);
  /// Disable radio TX and erase configured storage for reset or rebuild.
  bool formatFileSystem(bool rebuild = false);
  /// Return the primary filesystem used for identity and preferences.
  FILESYSTEM* getPrimaryFS() const { return _fs; }
  /// Return the optional filesystem used for contacts and channels.
  FILESYSTEM* getSecondaryFS() const { return _fsExtra; }
  /// Load the durable identity, creating one only on proven blank setup.
  bool loadMainIdentity(mesh::LocalIdentity &identity);
  /// Persist and verify the main device identity.
  bool saveMainIdentity(const mesh::LocalIdentity &identity, const mesh::LocalIdentity* current = nullptr);
  /// Load saved preferences and report whether a persisted TX grant is On.
  bool loadPrefs(NodePrefs& prefs);
  /// Persist companion preferences after checking the radio profile.
  bool savePrefs(NodePrefs& prefs, bool confirm = false);
  /// Mark a contact key for journal persistence.
  void markContact(const uint8_t* key) { contacts.mark(key); }
  /// Restore durable contacts through the host callbacks.
  void loadContacts(DataStoreHost* host);
  /// Persist changed contacts through the journal and optional filter.
  bool saveContacts(DataStoreHost* host, bool (*filter)(const ContactInfo& c) = NULL);
  /// Restore channel slots from the verified snapshot.
  void loadChannels(DataStoreHost* host);
  /// Persist and verify all channel slots.
  bool saveChannels(DataStoreHost* host);
  /// Read a stored advert blob by key and return its byte length.
  uint8_t getBlobByKey(const uint8_t key[], int key_len, uint8_t dest_buf[], size_t dest_capacity);
  /// Persist an advert blob and report whether verification succeeded.
  bool putBlobByKey(const uint8_t key[], int key_len, const uint8_t src_buf[], uint8_t len);
  /// Remove the advert blob for the supplied public key.
  bool deleteBlobByKey(const uint8_t key[], int key_len);
  /// Open a file for reading on the primary filesystem.
  File openRead(const char* filename);
  /// Open a file for reading on the specified filesystem.
  File openRead(FILESYSTEM* fs, const char* filename);
  /// Remove a primary filesystem file unless storage is blocked.
  bool removeFile(const char* filename);
  /// Remove a file from the specified filesystem unless storage is blocked.
  bool removeFile(FILESYSTEM* fs, const char* filename);
  /// Report used filesystem capacity in KiB.
  uint32_t getStorageUsedKb() const;
  /// Report total filesystem capacity in KiB.
  uint32_t getStorageTotalKb() const;

private:
  /// Choose the secondary filesystem when one is configured.
  FILESYSTEM* _getContactsChannelsFS() const { if (_fsExtra) return _fsExtra; return _fs;};
};
