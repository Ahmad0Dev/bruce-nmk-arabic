#include "passwords.h"
#include "mykeyboard.h"
#include "sd_functions.h"
#include <MD5Builder.h>
#include <esp_random.h>
#include <globals.h>
#include <mbedtls/gcm.h>
#include <mbedtls/md.h>
#include <mbedtls/pkcs5.h>
#include <mbedtls/platform_util.h>
#include <mbedtls/version.h>
#include <vector>

namespace {
constexpr unsigned KDF_ROUNDS = 10000;
constexpr size_t MAX_ENCRYPTED_FILE = 256 * 1024;
const char *V2_AAD = "Bruce Encrypted File v2 AES-256-GCM PBKDF2-SHA256 10000";

String hexEncode(const uint8_t *bytes, size_t length) {
    static const char hex[] = "0123456789ABCDEF";
    String result;
    if (!result.reserve(length * 2)) return "";
    for (size_t i=0; i<length; ++i) { result += hex[bytes[i]>>4]; result += hex[bytes[i]&15]; }
    return result;
}
int nibble(char c) {
    if(c>='0' && c<='9') return c-'0';
    if(c>='a' && c<='f') return c-'a'+10;
    if(c>='A' && c<='F') return c-'A'+10;
    return -1;
}
bool hexDecode(const String &text, std::vector<uint8_t> &bytes, bool legacy=false) {
    bytes.clear();
    if (legacy) {
        // v1 emitted space-separated bytes, sometimes only one hex digit.
        size_t pos=0;
        while(pos<text.length()) {
            while(pos<text.length() && isspace((unsigned char)text[pos])) ++pos;
            if(pos==text.length()) break;
            unsigned value=0, digits=0;
            while(pos<text.length() && !isspace((unsigned char)text[pos])) {
                int n=nibble(text[pos++]);
                if(n<0 || ++digits>2) return false;
                value=(value<<4)|n;
            }
            bytes.push_back(value);
        }
        return true;
    }
    if(text.length()%2) return false;
    bytes.reserve(text.length()/2);
    for(size_t i=0;i<text.length();i+=2) {
        int h=nibble(text[i]), l=nibble(text[i+1]);
        if(h<0 || l<0) return false;
        bytes.push_back((h<<4)|l);
    }
    return true;
}
String field(const String &doc, const char *name) {
    String prefix=String(name)+":";
    size_t start=0;
    while(start<doc.length()) {
        int end=doc.indexOf('\n',start); if(end<0) end=doc.length();
        String line=doc.substring(start,end);
        if(line.startsWith(prefix)) { line.remove(0,prefix.length()); line.trim(); return line; }
        start=end+1;
    }
    return "";
}
bool deriveKey(const String &password, const uint8_t *salt, uint8_t *key) {
#if MBEDTLS_VERSION_MAJOR >= 3
    return mbedtls_pkcs5_pbkdf2_hmac_ext(MBEDTLS_MD_SHA256,
        (const unsigned char*)password.c_str(),password.length(),
        salt,16,KDF_ROUNDS,32,key)==0;
#else
    mbedtls_md_context_t md;
    mbedtls_md_init(&md);
    int rc=mbedtls_md_setup(&md,mbedtls_md_info_from_type(MBEDTLS_MD_SHA256),1);
    if(!rc) rc=mbedtls_pkcs5_pbkdf2_hmac(&md,(const unsigned char*)password.c_str(),
        password.length(),salt,16,KDF_ROUNDS,32,key);
    mbedtls_md_free(&md);
    return rc==0;
#endif
}
bool validLegacyText(const std::vector<uint8_t> &text) {
    // Old XOR files have no authentication. Accept valid UTF-8 text, including Arabic.
    for(size_t i=0;i<text.size();) {
        uint32_t cp=text[i++];
        if(cp<0x80) {
            if((cp<32 && cp!='\n' && cp!='\r' && cp!='\t') || cp==127) return false;
            continue;
        }
        int rest; uint32_t minimum;
        if(cp>=0xC2 && cp<=0xDF) { cp&=31; rest=1; minimum=0x80; }
        else if(cp>=0xE0 && cp<=0xEF) { cp&=15; rest=2; minimum=0x800; }
        else if(cp>=0xF0 && cp<=0xF4) { cp&=7; rest=3; minimum=0x10000; }
        else return false;
        while(rest--) {
            if(i==text.size() || (text[i]&0xC0)!=0x80) return false;
            cp=(cp<<6)|(text[i++]&63);
        }
        if(cp<minimum || cp>0x10FFFF || (cp>=0xD800 && cp<=0xDFFF)) return false;
    }
    return true;
}
bool decryptDocument(const String &doc,const String &password,String &plain) {
    if(doc.length()>MAX_ENCRYPTED_FILE || field(doc,"Filetype")!="Bruce Encrypted File") return false;
    String version=field(doc,"Version");
    std::vector<uint8_t> data;
    if(version=="1") {
        if(field(doc,"Algo")!="XOR" || field(doc,"KeyDerivationAlgo")!="MD5" ||
            field(doc,"KeyDerivationPasses")!="10" || !hexDecode(field(doc,"Data"),data,true)) return false;
        MD5Builder md5; md5.begin(); md5.add(password); md5.calculate();
        uint8_t key[16]; md5.getBytes(key);
        // Old ten-pass writers hashed the same password repeatedly. Retain its
        // effective single digest ONLY for backward-compatible v1 reads.
        for(size_t i=0;i<data.size();++i) data[i]^=key[i%sizeof(key)];
        mbedtls_platform_zeroize(key,sizeof(key));
        if(!validLegacyText(data)) return false;
        plain=data.empty()?String(""):String((const char*)data.data(),data.size());
        return plain.length()==data.size();
    }
    if(version!="2" || field(doc,"Algo")!="AES-256-GCM" ||
        field(doc,"KeyDerivationAlgo")!="PBKDF2-SHA256" || field(doc,"KeyDerivationPasses")!=String(KDF_ROUNDS)) return false;
    std::vector<uint8_t> salt,nonce,tag;
    if(!hexDecode(field(doc,"Salt"),salt) || salt.size()!=16 ||
       !hexDecode(field(doc,"Nonce"),nonce) || nonce.size()!=12 ||
       !hexDecode(field(doc,"Tag"),tag) || tag.size()!=16 ||
       !hexDecode(field(doc,"Data"),data)) return false;
    uint8_t key[32]={};
    if(!deriveKey(password,salt.data(),key)) { mbedtls_platform_zeroize(key,sizeof(key)); return false; }
    std::vector<uint8_t> output(data.size()+1);
    mbedtls_gcm_context gcm; mbedtls_gcm_init(&gcm);
    int rc=mbedtls_gcm_setkey(&gcm,MBEDTLS_CIPHER_ID_AES,key,256);
    if(!rc) rc=mbedtls_gcm_auth_decrypt(&gcm,data.size(),nonce.data(),nonce.size(),
        (const uint8_t*)V2_AAD,strlen(V2_AAD),tag.data(),tag.size(),data.data(),output.data());
    mbedtls_gcm_free(&gcm); mbedtls_platform_zeroize(key,sizeof(key));
    if(!rc) plain=String((const char*)output.data(),data.size());
    mbedtls_platform_zeroize(output.data(),output.size());
    return !rc && plain.length()==data.size();
}
}
String encryptString(String &plaintext,const String &password) {
    if(password.isEmpty() || plaintext.length()>(MAX_ENCRYPTED_FILE-512)/2) return "";
    uint8_t salt[16],nonce[12],tag[16],key[32]={};
    esp_fill_random(salt,sizeof(salt)); esp_fill_random(nonce,sizeof(nonce));
    if(!deriveKey(password,salt,key)) { mbedtls_platform_zeroize(key,sizeof(key)); return ""; }
    std::vector<uint8_t> encrypted(plaintext.length()+1);
    mbedtls_gcm_context gcm; mbedtls_gcm_init(&gcm);
    int rc=mbedtls_gcm_setkey(&gcm,MBEDTLS_CIPHER_ID_AES,key,256);
    if(!rc) rc=mbedtls_gcm_crypt_and_tag(&gcm,MBEDTLS_GCM_ENCRYPT,plaintext.length(),
        nonce,sizeof(nonce),(const uint8_t*)V2_AAD,strlen(V2_AAD),
        (const uint8_t*)plaintext.c_str(),encrypted.data(),sizeof(tag),tag);
    mbedtls_gcm_free(&gcm); mbedtls_platform_zeroize(key,sizeof(key));
    if(rc) return "";
    String saltHex=hexEncode(salt,sizeof(salt)), nonceHex=hexEncode(nonce,sizeof(nonce));
    String tagHex=hexEncode(tag,sizeof(tag)), dataHex=hexEncode(encrypted.data(),plaintext.length());
    if(saltHex.length()!=32 || nonceHex.length()!=24 || tagHex.length()!=32 || dataHex.length()!=2*plaintext.length()) return "";
    String output;
    if(!output.reserve(dataHex.length()+384)) return "";
    const char *prefix="Filetype: Bruce Encrypted File\nVersion: 2\nAlgo: AES-256-GCM\n"
        "KeyDerivationAlgo: PBKDF2-SHA256\nKeyDerivationPasses: 10000\nSalt: ";
    output=String(prefix)+saltHex+"\nNonce: "+nonceHex+"\nTag: "+tagHex+"\nData: "+dataHex+"\n";
    const size_t expected=strlen(prefix)+32+8+24+6+32+7+dataHex.length()+1;
    return output.length()==expected ? output : String("");
}
String decryptString(String &ciphertext,const String &password) {
    String plain;
    if(!decryptDocument(ciphertext,password,plain)) return "";
    return plain;
}
String readDecryptedFile(FS &fs,String filepath) {
    if(cachedPassword.isEmpty()) {
        cachedPassword=keyboard("",64,"Password:",true);
        if(cachedPassword.isEmpty() || cachedPassword=="\x1B") { cachedPassword=""; return ""; }
    }
    File file=fs.open(filepath,FILE_READ);
    if(!file || file.isDirectory() || file.size()>MAX_ENCRYPTED_FILE) return "";
    size_t expected=file.size();
    String doc=file.readString(); file.close();
    String plain;
    if(doc.length()!=expected || !decryptDocument(doc,cachedPassword,plain)) {
        cachedPassword="";
        displayError("decryption failed (invalid password?)");
        return "";
    }
    return plain;
}
