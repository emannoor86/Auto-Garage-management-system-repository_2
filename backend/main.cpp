#include <httplib.h>
#include <nlohmann/json.hpp>
#include <mysql.h>
#include <openssl/evp.h>
#include <openssl/rand.h>
#include <openssl/sha.h>
#include <iomanip>
#include <sstream>
#include <iostream>
#include <cstdlib>
#include <memory>
#include <string>
#include <vector>
#include <algorithm>

using json = nlohmann::json;

static std::string env(const char* key, const std::string& fallback="") {
    const char* v = std::getenv(key); return v ? v : fallback;
}
static int envInt(const char* key, int fallback) {
    try { return std::stoi(env(key)); } catch (...) { return fallback; }
}
static std::string hex(const unsigned char* data, size_t n) {
    std::ostringstream out;
    for (size_t i=0;i<n;i++) out << std::hex << std::setw(2) << std::setfill('0') << (int)data[i];
    return out.str();
}
static std::string randomHex(size_t bytes=32) {
    std::vector<unsigned char> b(bytes);
    if (RAND_bytes(b.data(), (int)b.size()) != 1) throw std::runtime_error("Secure random generator failed");
    return hex(b.data(), b.size());
}
static std::string sha256(const std::string& s) {
    unsigned char digest[SHA256_DIGEST_LENGTH];
    SHA256(reinterpret_cast<const unsigned char*>(s.data()), s.size(), digest);
    return hex(digest, sizeof(digest));
}
static std::string passwordHash(const std::string& password) {
    const std::string salt = randomHex(16);
    unsigned char out[32];
    if (PKCS5_PBKDF2_HMAC(password.c_str(), (int)password.size(),
        reinterpret_cast<const unsigned char*>(salt.data()), (int)salt.size(),
        210000, EVP_sha256(), sizeof(out), out) != 1)
        throw std::runtime_error("Password hashing failed");
    return "pbkdf2_sha256$210000$" + salt + "$" + hex(out, sizeof(out));
}
static bool verifyPassword(const std::string& password, const std::string& stored) {
    try {
        std::stringstream ss(stored); std::string alg, rounds, salt, expected;
        std::getline(ss, alg, '$'); std::getline(ss, rounds, '$');
        std::getline(ss, salt, '$'); std::getline(ss, expected, '$');
        if (alg != "pbkdf2_sha256") return false;
        int n = std::stoi(rounds); unsigned char out[32];
        if (PKCS5_PBKDF2_HMAC(password.c_str(), (int)password.size(),
            reinterpret_cast<const unsigned char*>(salt.data()), (int)salt.size(),
            n, EVP_sha256(), sizeof(out), out) != 1) return false;
        return hex(out, sizeof(out)) == expected;
    } catch (...) { return false; }
}

class Database {
    MYSQL* db = nullptr;
public:
    Database() {
        db = mysql_init(nullptr);
        if (!db) throw std::runtime_error("mysql_init failed");
        unsigned int timeout = 5;
        mysql_options(db, MYSQL_OPT_CONNECT_TIMEOUT, &timeout);
        if (!mysql_real_connect(db, env("DB_HOST","db").c_str(), env("DB_USER").c_str(),
            env("DB_PASSWORD").c_str(), env("DB_NAME","autogarage").c_str(),
            envInt("DB_PORT",3306), nullptr, 0)) {
            std::string e = mysql_error(db); mysql_close(db); db=nullptr;
            throw std::runtime_error("Database connection failed: " + e);
        }
        mysql_set_character_set(db, "utf8mb4");
    }
    ~Database(){ if(db) mysql_close(db); }
    Database(const Database&) = delete;
    Database& operator=(const Database&) = delete;

    std::string esc(const std::string& s) {
        std::string out(s.size()*2+1, '\0');
        unsigned long n = mysql_real_escape_string(db, out.data(), s.c_str(), (unsigned long)s.size());
        out.resize(n); return out;
    }
    bool exec(const std::string& q) {
        if(mysql_query(db,q.c_str()) != 0) { std::cerr << mysql_error(db) << "\n"; return false; }
        MYSQL_RES* r=mysql_store_result(db); if(r) mysql_free_result(r); return true;
    }
    json rows(const std::string& q) {
        json result=json::array();
        if(mysql_query(db,q.c_str()) != 0) throw std::runtime_error(mysql_error(db));
        MYSQL_RES* res=mysql_store_result(db); if(!res) return result;
        int n=mysql_num_fields(res); MYSQL_ROW row;
        while((row=mysql_fetch_row(res))) {
            MYSQL_FIELD* fields=mysql_fetch_fields(res); json item=json::object();
            for(int i=0;i<n;i++) item[fields[i].name] = row[i] ? json(row[i]) : json(nullptr);
            result.push_back(item);
        }
        mysql_free_result(res); return result;
    }
    long long insertId(){ return (long long)mysql_insert_id(db); }
};

struct User {
    long long id=0; std::string username, fullName, role;
};
class AuthService {
    int timeoutMinutes;
public:
    explicit AuthService(int t):timeoutMinutes(t){}
    bool createSession(Database& db, long long userId, std::string& rawToken) {
        rawToken=randomHex(32); std::string tokenHash=sha256(rawToken);
        return db.exec("INSERT INTO sessions(user_id,token_hash,expires_at) VALUES("+
            std::to_string(userId)+",'"+db.esc(tokenHash)+"',DATE_ADD(NOW(),INTERVAL "+
            std::to_string(timeoutMinutes)+" MINUTE))");
    }
    bool currentUser(Database& db, const httplib::Request& req, User& user) {
        auto cookie=req.get_header_value("Cookie");
        const std::string marker="AGSESSION="; auto p=cookie.find(marker);
        if(p==std::string::npos) return false;
        p += marker.size(); auto e=cookie.find(';',p);
        std::string token=cookie.substr(p,e==std::string::npos?std::string::npos:e-p);
        if(token.empty() || token.size()>128) return false;
        auto found=db.rows("SELECT u.id,u.username,u.full_name,u.role FROM sessions s "
            "JOIN users u ON u.id=s.user_id WHERE s.token_hash='"+db.esc(sha256(token))+
            "' AND s.expires_at>NOW() AND u.is_active=1 LIMIT 1");
        if(found.empty()) return false;
        user.id=std::stoll(found[0]["id"].get<std::string>());
        user.username=found[0]["username"]; user.fullName=found[0]["full_name"]; user.role=found[0]["role"];
        db.exec("UPDATE sessions SET last_seen=NOW(),expires_at=DATE_ADD(NOW(),INTERVAL "+
            std::to_string(timeoutMinutes)+" MINUTE) WHERE token_hash='"+db.esc(sha256(token))+"'");
        return true;
    }
};
static bool allowed(const User& u, const std::vector<std::string>& roles) {
    return std::find(roles.begin(),roles.end(),u.role)!=roles.end();
}
static void reply(httplib::Response& res, int status, const json& j) {
    res.status=status; res.set_content(j.dump(),"application/json; charset=utf-8");
}
static json bodyJson(const httplib::Request& req) {
    try { return json::parse(req.body); } catch (...) { return json::object(); }
}
static void setSessionCookie(httplib::Response& res, const std::string& token) {
    std::string cookie="AGSESSION="+token+"; HttpOnly; SameSite=Lax; Path=/";
    if(env("COOKIE_SECURE","false")=="true") cookie += "; Secure";
    res.set_header("Set-Cookie",cookie);
}
static std::string cookieToken(const httplib::Request& req) {
    auto c=req.get_header_value("Cookie"); std::string m="AGSESSION=";
    auto p=c.find(m); if(p==std::string::npos) return "";
    p+=m.size(); auto e=c.find(';',p); return c.substr(p,e==std::string::npos?std::string::npos:e-p);
}

int main() {
    httplib::Server server;
    const int timeout=std::max(1,envInt("SESSION_TIMEOUT_MINUTES",20));
    AuthService auth(timeout);

    server.set_mount_point("/", "/app/frontend");
    server.Get("/api/health",[](const httplib::Request&,httplib::Response& res){ reply(res,200,{{"status","ok"}}); });

    // Bootstrap one owner account on a new database. Disable after first successful creation.
    if(env("BOOTSTRAP_ADMIN","false")=="true") {
        try {
            Database db;
            auto existing=db.rows("SELECT id FROM users WHERE username='owner' LIMIT 1");
            if(existing.empty()) {
                std::string pw=env("BOOTSTRAP_ADMIN_PASSWORD");
                if(pw.size()<14) throw std::runtime_error("BOOTSTRAP_ADMIN_PASSWORD must be at least 14 characters");
                db.exec("INSERT INTO users(username,full_name,password_hash,role) VALUES('owner','Garage Owner','"+
                    db.esc(passwordHash(pw))+"','garage_owner')");
                std::cout<<"Initial owner account created.\n";
            }
        } catch(const std::exception& e) { std::cerr<<"Bootstrap: "<<e.what()<<"\n"; }
    }

    server.Post("/api/login",[](const httplib::Request& req,httplib::Response& res){
        try {
            auto b=bodyJson(req); std::string username=b.value("username",""), password=b.value("password","");
            if(username.empty() || password.empty() || username.size()>60 || password.size()>200) {
                reply(res,400,{{"error","Enter username and password"}}); return;
            }
            Database db;
            auto u=db.rows("SELECT id,username,full_name,password_hash,role FROM users WHERE username='"+db.esc(username)+"' AND is_active=1 LIMIT 1");
            if(u.empty() || !verifyPassword(password,u[0]["password_hash"])) {
                reply(res,401,{{"error","Invalid username or password"}}); return;
            }
            std::string token; AuthService a(envInt("SESSION_TIMEOUT_MINUTES",20));
            if(!a.createSession(db,std::stoll(u[0]["id"].get<std::string>()),token)) {
                reply(res,500,{{"error","Could not create session"}}); return;
            }
            setSessionCookie(res,token);
            reply(res,200,{{"message","Login successful"},{"user",{{"username",u[0]["username"]},{"full_name",u[0]["full_name"]},{"role",u[0]["role"]}}}});
        } catch(const std::exception& e){ reply(res,500,{{"error","Server error"}}); std::cerr<<e.what()<<"\n"; }
    });

    server.Post("/api/logout",[](const httplib::Request& req,httplib::Response& res){
        try {
            std::string token=cookieToken(req);
            if(!token.empty()){ Database db; db.exec("DELETE FROM sessions WHERE token_hash='"+db.esc(sha256(token))+"'"); }
            res.set_header("Set-Cookie","AGSESSION=; HttpOnly; SameSite=Lax; Path=/; Max-Age=0");
            reply(res,200,{{"message","Logged out"}});
        } catch(...){ reply(res,500,{{"error","Logout failed"}}); }
    });

    // Only the garage owner can create accounts and assign roles (FR-16).
    server.Post("/api/users",[&auth](const httplib::Request& req,httplib::Response& res){
        try {
            Database db; User actor;
            if(!auth.currentUser(db,req,actor)){reply(res,401,{{"error","Login required"}});return;}
            if(actor.role!="garage_owner"){reply(res,403,{{"error","Only the garage owner can create users"}});return;}
            auto b=bodyJson(req);
            std::string username=b.value("username",""), fullName=b.value("full_name","");
            std::string password=b.value("password",""), role=b.value("role","");
            const std::vector<std::string> roles={"garage_owner","service_manager","technician","inventory_staff","accountant"};
            if(username.empty()||fullName.empty()||password.size()<12||username.size()>60||fullName.size()>120||
               std::find(roles.begin(),roles.end(),role)==roles.end()){
                reply(res,400,{{"error","Provide username, full name, a password of at least 12 characters, and a valid role"}});return;
            }
            bool ok=db.exec("INSERT INTO users(username,full_name,password_hash,role) VALUES('"+
                db.esc(username)+"','"+db.esc(fullName)+"','"+db.esc(passwordHash(password))+"','"+db.esc(role)+"')");
            if(!ok){reply(res,409,{{"error","Could not create user. Username may already exist."}});return;}
            reply(res,201,{{"message","User created"},{"id",db.insertId()}});
        } catch(const std::exception& e){std::cerr<<e.what()<<"\n";reply(res,500,{{"error","Could not create user"}});}
    });

    server.Get("/api/me",[&auth](const httplib::Request& req,httplib::Response& res){
        try { Database db; User u; if(!auth.currentUser(db,req,u)){reply(res,401,{{"error","Login required"}});return;}
            reply(res,200,{{"id",u.id},{"username",u.username},{"full_name",u.fullName},{"role",u.role}});
        } catch(...){reply(res,500,{{"error","Server error"}});}
    });

    server.Get("/api/customers",[&auth](const httplib::Request& req,httplib::Response& res){
        try { Database db; User u; if(!auth.currentUser(db,req,u)){reply(res,401,{{"error","Login required"}});return;}
            auto q=req.has_param("q")?req.get_param_value("q"):"";
            std::string filter=q.empty()?"":" WHERE full_name LIKE '%"+db.esc(q)+"%' OR phone LIKE '%"+db.esc(q)+"%'";
            reply(res,200,db.rows("SELECT id,full_name,phone,email,address,created_at FROM customers"+filter+" ORDER BY id DESC LIMIT 200"));
        } catch(...){reply(res,500,{{"error","Could not load customers"}});}
    });

    server.Post("/api/customers",[&auth](const httplib::Request& req,httplib::Response& res){
        try { Database db; User u; if(!auth.currentUser(db,req,u)){reply(res,401,{{"error","Login required"}});return;}
            if(!allowed(u,{"garage_owner","service_manager"})){reply(res,403,{{"error","Your role cannot add customers"}});return;}
            auto b=bodyJson(req); std::string name=b.value("full_name",""), phone=b.value("phone","");
            if(name.empty()||phone.empty()||name.size()>120||phone.size()>30){reply(res,400,{{"error","Name and phone are required"}});return;}
            db.exec("INSERT INTO customers(full_name,phone,email,address) VALUES('"+db.esc(name)+"','"+db.esc(phone)+"','"+db.esc(b.value("email",""))+"','"+db.esc(b.value("address",""))+"')");
            reply(res,201,{{"message","Customer added"},{"id",db.insertId()}});
        } catch(...){reply(res,500,{{"error","Could not add customer"}});}
    });

    server.Put(R"(/api/customers/(\d+))",[&auth](const httplib::Request& req,httplib::Response& res){
        try { Database db; User u; if(!auth.currentUser(db,req,u)){reply(res,401,{{"error","Login required"}});return;}
            if(!allowed(u,{"garage_owner","service_manager"})){reply(res,403,{{"error","Your role cannot update customers"}});return;}
            auto b=bodyJson(req); std::string name=b.value("full_name",""), phone=b.value("phone","");
            if(name.empty()||phone.empty()){reply(res,400,{{"error","Name and phone are required"}});return;}
            db.exec("UPDATE customers SET full_name='"+db.esc(name)+"',phone='"+db.esc(phone)+"',email='"+db.esc(b.value("email",""))+"',address='"+db.esc(b.value("address",""))+"' WHERE id="+req.matches[1].str());
            reply(res,200,{{"message","Customer updated"}});
        } catch(...){reply(res,500,{{"error","Could not update customer"}});}
    });

    server.Get("/api/vehicles",[&auth](const httplib::Request& req,httplib::Response& res){
        try { Database db; User u; if(!auth.currentUser(db,req,u)){reply(res,401,{{"error","Login required"}});return;}
            reply(res,200,db.rows("SELECT v.id,v.customer_id,c.full_name AS customer_name,v.make,v.model,v.model_year,v.vin,v.registration_no FROM vehicles v JOIN customers c ON c.id=v.customer_id ORDER BY v.id DESC LIMIT 200"));
        } catch(...){reply(res,500,{{"error","Could not load vehicles"}});}
    });

    server.Post("/api/vehicles",[&auth](const httplib::Request& req,httplib::Response& res){
        try { Database db; User u; if(!auth.currentUser(db,req,u)){reply(res,401,{{"error","Login required"}});return;}
            if(!allowed(u,{"garage_owner","service_manager"})){reply(res,403,{{"error","Your role cannot register vehicles"}});return;}
            auto b=bodyJson(req); long long cid=b.value("customer_id",0LL);
            std::string make=b.value("make",""), model=b.value("model","");
            if(cid<=0||make.empty()||model.empty()){reply(res,400,{{"error","Customer, make and model are required"}});return;}
            std::string year=b.contains("model_year")?std::to_string(b["model_year"].get<int>()):"NULL";
            db.exec("INSERT INTO vehicles(customer_id,make,model,model_year,vin,registration_no) VALUES("+std::to_string(cid)+",'"+db.esc(make)+"','"+db.esc(model)+"',"+year+",'"+db.esc(b.value("vin",""))+"','"+db.esc(b.value("registration_no",""))+"')");
            reply(res,201,{{"message","Vehicle registered"},{"id",db.insertId()}});
        } catch(...){reply(res,500,{{"error","Could not register vehicle. Check customer ID and unique VIN/registration"}});}
    });

    server.listen("0.0.0.0",envInt("PORT",8080));
}
