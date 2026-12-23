// PTAPI output mode for oeedger8r-cpp.
#pragma once
#include <fstream>
#include <set>
#include "ast.h"

namespace ptapi {
using std::string;

static void
reject(const string& name)
{
    fprintf(stderr, "unsupported PTAPI declaration: %s\n", name.c_str());
    exit(1);
}

static bool
is_string(const Decl *p)
{
    const auto *a = p->attrs_;
    const auto *t = p->type_;

    if (!p->dims_ && t->tag_ == Int && !a)
        return false;
    if (p->dims_ || t->tag_ != Ptr || t->t_->tag_ != Const ||
        t->t_->t_->tag_ != Char || !a || !a->in_ || !a->string_ ||
        a->out_ || a->inout_ || a->isptr_ || a->isary_ || a->user_check_ || !a->size_.is_empty() ||
        !a->count_.is_empty())
        reject(p->name_);
    return true;
}

static void
side(const string& dir, bool tee, const std::vector<Function*>& local,
     const std::vector<Function*>& remote)
{
    string base = tee ? "app_t" : "app_u";
    std::ofstream h(dir + base + ".h"), c(dir + base + ".c");
    h.exceptions(std::ios::badbit | std::ios::failbit);
    c.exceptions(std::ios::badbit | std::ios::failbit);
    h << "#pragma once\n#include \"ptapi.h\"\n";
    c << "#include \"transport.h\"\n#include \"" << base << ".h\"\n\n";
    c << "int\n" << (tee ? "pt_trusted" : "pt_untrusted")
      << "(struct pt_frame *req, int *ret)\n{\n    switch (req->fn) {\n";
    unsigned id = 0;
    for (auto *f : local) {
        string args, decl;
        c << "    case " << id++ << ":\n";
        for (size_t i = 0; i < f->params_.size(); ++i) {
            bool str = is_string(f->params_[i]);
            string index = "[" + std::to_string(i) + "]";
            if (i) {
                args += ", ";
                decl += ", ";
            }
            decl += str ? "const char *" : "int";
            args += (str ? "req->text" : "req->arg") + index;
            if (str)
                c << "        if (req->text" << index << "[PT_STRING - 1])\n"
                  << "            return PTAPI_PROTOCOL;\n";
        }
        h << "extern int " << f->name_ << "(" << (decl.empty() ? "void" : decl) << ");\n";
        c << "        *ret = " << f->name_ << "(" << args << ");\n"
          << "        return PTAPI_OK;\n";
    }
    c << "    default:\n        return PTAPI_PROTOCOL;\n    }\n}\n";
    id = 0;
    for (auto *f : remote) {
        string sig = f->name_ + (tee ? "(int *ret" : "(ptapi_id_t id, int *ret");
        string body;
        for (size_t i = 0; i < f->params_.size(); ++i) {
            string n = std::to_string(i);
            if (is_string(f->params_[i])) {
                sig += ", const char *a" + n;
                body += "    if (pt_copy(req.text[" + n + "], a" + n + "))\n"
                        "        return PTAPI_INVALID;\n";
            } else {
                sig += ", int a" + n;
                body += "    req.arg[" + n + "] = a" + n + ";\n";
            }
        }
        sig += ")";
        h << "#define " << f->name_ << " pt_proxy_" << f->name_ << "\n"
          << "extern ptapi_status_t " << sig << ";\n";
        c << "\nptapi_status_t\n" << sig << "\n{\n"
          << "    struct pt_frame req = { .fn = " << id++ << " };\n\n"
          << "    if (!ret)\n        return PTAPI_INVALID;\n" << body
          << "    return " << (tee ? "pt_exit(" : "pt_enter(id, ") << "&req, ret);\n}\n";
    }
    h.close();
    c.close();
}
}

static void
emit_ptapi(Edl *edl, const std::string& t, const std::string& u)
{
    std::set<std::string> names;
    if (!edl->types_.empty() || !edl->includes_.empty())
        ptapi::reject(edl->name_);
    for (auto *list : {&edl->trusted_funcs_, &edl->untrusted_funcs_}) {
        for (auto *f : *list) {
            if (f->rtype_->tag_ != Int || f->params_.size() > 4 ||
                f->switchless_ || f->errno_ || !names.insert(f->name_).second)
                ptapi::reject(f->name_);
            for (auto *p : f->params_)
                ptapi::is_string(p);
        }
    }
    ptapi::side(t, true, edl->trusted_funcs_, edl->untrusted_funcs_);
    ptapi::side(u, false, edl->untrusted_funcs_, edl->trusted_funcs_);
}
