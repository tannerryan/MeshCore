#include <gtest/gtest.h>
#include "helpers/ConfigSerializer.h"

#define ESP32
#include "helpers/CommonCLI.h"
#undef ESP32

#define TEST_INT_S  "56"
#define TEST_INT     56
#define TEST_FLOAT_S  "-6.123"
#define TEST_FLOAT     -6.1230f
#define TEST_DOUBLE_S "12.123456"
#define TEST_DOUBLE    12.123456

/// Text input stream for serializer tests.
class MockInputStream : public Stream {
    const char* _text;
    int pos, len;
public:
    /// Initialize the serializer input from fixture text.
    MockInputStream(const char* text) : _text(text) { pos = 0; len = strlen(text); }
    /// Return unread bytes from the simulated input stream.
    int available() override { return len - pos; }
    /// Read one byte from the simulated input stream.
    int read() override { if (pos < len) { return _text[pos++]; } return -1; }
    /// Inspect the next simulated input byte without consuming it.
    int peek() override { if (pos < len) { return _text[pos]; } return -1; }
};

/// Missing intervals retain the role defaults. Invalid intervals cannot start adverts.
TEST(ServerPrefs, RestoresOnlySupportedValues) {
  NodePrefs prefs;
  prefs.advert_interval = 120;
  prefs.flood_advert_interval = 23;
  MockInputStream missing("{radio:{hash_mode:3},gps:{ffix:536870912,int:86401}}");
  ASSERT_TRUE(prefs.loadSerial(missing));
  EXPECT_EQ(prefs.advert_interval, 120);
  EXPECT_EQ(prefs.flood_advert_interval, 23);
  EXPECT_EQ(prefs.path_hash_mode, 1);
  EXPECT_EQ(prefs.gps_first_fix, -1);
  EXPECT_EQ(prefs.gps_interval, 0U);

  MockInputStream local("{adv_int:{},f_adv_int:3}");
  ASSERT_TRUE(prefs.loadSerial(local));
  EXPECT_EQ(prefs.advert_interval, 0);
  EXPECT_EQ(prefs.flood_advert_interval, 3);
  MockInputStream flood("{adv_int:30,f_adv_int:{hours:23}}");
  ASSERT_TRUE(prefs.loadSerial(flood));
  EXPECT_EQ(prefs.advert_interval, 30);
  EXPECT_EQ(prefs.flood_advert_interval, 0);

  MockInputStream invalid("{adv_int:29,f_adv_int:169,gps:{ffix:0,int:86400}}");
  ASSERT_TRUE(prefs.loadSerial(invalid));
  EXPECT_EQ(prefs.advert_interval, 0);
  EXPECT_EQ(prefs.flood_advert_interval, 0);
  EXPECT_EQ(prefs.gps_first_fix, 0);
  EXPECT_EQ(prefs.gps_interval, 86400U);
  EXPECT_FALSE(prefs.isDirty());
}

/// Bounded byte capture stream for serializer output.
class MockPrintStream : public Stream {
    int len = 0;
    uint8_t _buf[1024];

public:
    /// Write bytes to the simulated output stream.
    size_t write(uint8_t b) override {
        if (len < sizeof(_buf)) {
            _buf[len++] = b;
            return 1;
        }
        return 0;
    }

    /// Return captured output length in bytes.
    int getLength() const { return len; }
    /// Return the captured serialized bytes.
    const uint8_t* getBytes() const { return _buf; }
};

/// The repeater never reads or writes its administrator password in preferences.
TEST(ServerPrefs, RepeaterUsesOnlyTheSeparateAdminRecord) {
  NodePrefs prefs(false);
  strcpy(prefs.password, "current");
  MockInputStream input("{pass:\"other\",guest:\"visitor\"}");
  ASSERT_TRUE(prefs.loadSerial(input));
  EXPECT_STREQ(prefs.password, "current");
  EXPECT_STREQ(prefs.guest_password, "visitor");
  MockPrintStream saved;
  ASSERT_TRUE(prefs.saveSerial(saved, true, true));
  const std::string bytes((const char*)saved.getBytes(), saved.getLength());
  EXPECT_EQ(bytes.find("current"), std::string::npos);
  EXPECT_NE(bytes.find("visitor"), std::string::npos);
}

/// Only local room and sensor preferences include their role login.
TEST(ServerPrefs, PasswordsSurviveRestartButStayOutOfExports) {
  NodePrefs prefs;
  strcpy(prefs.password, "fixture-admin");
  strcpy(prefs.ethernet_password, "fixture-net");
  strcpy(prefs.guest_password, "fixture-guest");
  strcpy(prefs.ro_password, "fixture-read");
  MockPrintStream saved;
  ASSERT_TRUE(prefs.saveSerial(saved, true, true));
  const std::string bytes((const char*)saved.getBytes(), saved.getLength());
  MockInputStream input(bytes.c_str());
  NodePrefs loaded;
  ASSERT_TRUE(loaded.loadSerial(input));
  EXPECT_STREQ(loaded.password, prefs.password);
  EXPECT_STREQ(loaded.ethernet_password, prefs.ethernet_password);
  EXPECT_STREQ(loaded.guest_password, prefs.guest_password);
  EXPECT_STREQ(loaded.ro_password, prefs.ro_password);
  MockPrintStream output;
  ASSERT_TRUE(loaded.saveSerial(output));
  const std::string exported((const char*)output.getBytes(), output.getLength());
  EXPECT_EQ(exported.find("fixture-"), std::string::npos);
}

/// Serializer fixture with scalar, flag and text fields.
class TestStruct : public ConfigSerializer {
  protected:
    /// Describe the fields serialized by this fixture.
    void structure() override {
        def("age", age);
        def("flags", flags);
        def("name", name, sizeof(name));
    }
  public:
    int32_t age;
    char    name[16];
    uint8_t flags;
};

// ── saveSerial: basic ───────────────────────────────────────────────────────

/// Preserve scalar and text fields in the serialized byte sequence.
TEST(ConfigSerializer, SaveSerial_Basic) {
    MockPrintStream s;
    TestStruct data;

    data.age = TEST_INT;
    data.flags = TEST_INT;
    strcpy(data.name, "Scott");

    bool success = data.saveSerial(s);
    EXPECT_TRUE(success);

    auto l = s.getLength();
    const char* expect = "{age:" TEST_INT_S ",flags:" TEST_INT_S ",name:\"Scott\"}";
    EXPECT_EQ(strlen(expect), l);

    bool match = memcmp(s.getBytes(), expect, l) == 0;
    EXPECT_TRUE(match);
}


/// Escape quotes and newlines without changing other serialized fields.
TEST(ConfigSerializer, SaveSerial_EscChars) {
    MockPrintStream s;
    TestStruct data;

    data.age = TEST_INT;
    data.flags = TEST_INT;
    strcpy(data.name, "\"Scott\"\n");

    bool success = data.saveSerial(s);
    EXPECT_TRUE(success);

    auto l = s.getLength();
    const char* expect = "{age:" TEST_INT_S ",flags:" TEST_INT_S ",name:\"\\\"Scott\\\"\\n\"}";
    EXPECT_EQ(strlen(expect), l);

    bool match = memcmp(s.getBytes(), expect, l) == 0;
    EXPECT_TRUE(match);
}

// ── loadSerial: basic ───────────────────────────────────────────────────────

/// Restore scalar and text fields from a complete object.
TEST(ConfigSerializer, LoadSerial_Basic) {
    MockInputStream s("{age:" TEST_INT_S ",flags:" TEST_INT_S ",name:\"Scott\"}");
    TestStruct data;

    bool success = data.loadSerial(s);
    EXPECT_TRUE(success);

    EXPECT_EQ(TEST_INT, data.age);
    EXPECT_EQ(TEST_INT, data.flags);
    bool match = strcmp("Scott", data.name) == 0;
    EXPECT_TRUE(match);
}

/// Accept whitespace around object fields and separators.
TEST(ConfigSerializer, LoadSerial_HandleWhitespace) {
    MockInputStream s("  { age:  " TEST_INT_S " ,  flags:  " TEST_INT_S " ,  name:  \"Scott\" }  ");
    TestStruct data;

    bool success = data.loadSerial(s);
    EXPECT_TRUE(success);

    EXPECT_EQ(TEST_INT, data.age);
    EXPECT_EQ(TEST_INT, data.flags);
    bool match = strcmp("Scott", data.name) == 0;
    EXPECT_TRUE(match);
}

/// Decode escaped quotes and newlines in a text field.
TEST(ConfigSerializer, LoadSerial_EscChars) {
    MockInputStream s("{age:" TEST_INT_S ",flags:" TEST_INT_S ",name:\"\\\"Scott\\\"\\n\"}");
    TestStruct data;

    bool success = data.loadSerial(s);
    EXPECT_TRUE(success);

    bool match = strcmp("\"Scott\"\n", data.name) == 0;
    EXPECT_TRUE(match);
}

/// Reject an object without its closing brace.
TEST(ConfigSerializer, LoadSerial_UnmatchedBraces) {
    MockInputStream s("{age:" TEST_INT_S ",flags:" TEST_INT_S ",name:\"Scott\"");
    TestStruct data;

    bool success = data.loadSerial(s);
    EXPECT_FALSE(success);
}

/// Reject adjacent fields without comma separators.
TEST(ConfigSerializer, LoadSerial_MissingCommas) {
    MockInputStream s("{age:" TEST_INT_S " flags:" TEST_INT_S " name:\"Scott\"}");
    TestStruct data;

    bool success = data.loadSerial(s);
    EXPECT_FALSE(success);
}

/// Ignore unknown fields without changing omitted known fields.
TEST(ConfigSerializer, LoadSerial_IgnoreUnknowns) {
    MockInputStream s("{age:" TEST_INT_S ",xxx:" TEST_INT_S ",name:\"Scott\"}");
    TestStruct data;
    data.flags = 1;

    // should ignore the 'xxx' property
    bool success = data.loadSerial(s);
    EXPECT_TRUE(success);

    EXPECT_EQ(TEST_INT, data.age);
    EXPECT_EQ(1, data.flags);   // flags should be unmodified
    bool match = strcmp("Scott", data.name) == 0;
    EXPECT_TRUE(match);
}

/// Serializer fixture containing nested objects.
class TestNested : public ConfigSerializer {
    /// Nested serializer fixture used by the parent structure.
    class Inner : public ConfigSerializer {
      protected:
        /// Declare no fields to exercise empty nested objects.
        void structure() override { }   // no properties, so it writes as '{}'
    };
    Inner inner;
  protected:
    /// Describe the fields serialized by this fixture.
    void structure() override {
        def("age", age);
        def("inner", inner);
        def("name", name, sizeof(name));   // comes *after* the empty sub-object
    }
  public:
    int32_t age;
    char    name[16];
};

/// Continue loading fields after an empty nested object.
TEST(ConfigSerializer, LoadSerial_EmptyObject) {
    MockInputStream s("{age:" TEST_INT_S ",inner:{},name:\"Scott\"}");
    TestNested data;
    data.name[0] = 0;

    bool success = data.loadSerial(s);
    EXPECT_TRUE(success);

    EXPECT_EQ(TEST_INT, data.age);
    bool match = strcmp("Scott", data.name) == 0;
    EXPECT_TRUE(match);   // properties after an empty object must still load
}

/// Continue loading fields after a whitespace-only nested object.
TEST(ConfigSerializer, LoadSerial_EmptyObjectWithWhitespace) {
    MockInputStream s("{age:" TEST_INT_S ",inner:{  },name:\"Scott\"}");
    TestNested data;
    data.name[0] = 0;

    bool success = data.loadSerial(s);
    EXPECT_TRUE(success);
    bool match = strcmp("Scott", data.name) == 0;
    EXPECT_TRUE(match);
}

/// Accept the full unsigned period range without wrapping invalid values.
TEST(ConfigSerializer, UnsignedSeconds) {
    struct Period : ConfigSerializer {
        uint32_t seconds = 0;
        void structure() override { def("seconds", seconds); }
    } period;
    MockInputStream maximum("{seconds:4294967295}");
    ASSERT_TRUE(period.loadSerial(maximum));
    EXPECT_EQ(period.seconds, UINT32_MAX);

    for (const char* input : {"{seconds:4294967296}", "{seconds:-1}", "{seconds:12x}"}) {
        MockInputStream invalid(input);
        period.seconds = 77;
        period.loadSerial(invalid);
        EXPECT_EQ(period.seconds, 77U);
    }
}

/// Run configuration serialization and parsing checks.
int main(int argc, char** argv) {
    ::testing::InitGoogleTest(&argc, argv);
    return RUN_ALL_TESTS();
}
