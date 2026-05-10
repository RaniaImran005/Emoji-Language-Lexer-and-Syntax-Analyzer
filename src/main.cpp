#include "raylib.h"
#include <iostream>
#include <sstream>
#include <vector>
#include <map>
#include <string>

using namespace std;

// ============================================================
//  TOKEN
// ============================================================
struct Token
{
    string type;
    string value;
};

// ============================================================
//  SYNTAX-ANALYSIS RESULT
// ============================================================
struct SyntaxResult
{
    bool valid;
    string rule;
    string detail;
};

// ============================================================
//  TOKEN-CLASSIFICATION HELPERS
// ============================================================
bool isDataType(const string &t) { return t == "🔢" || t == "🔠" || t == "🔡" || t == "🏁" || t == "💯" || t == "⛓"; }
bool isBoolean(const string &t) { return t == "true" || t == "false"; }
bool isSymbol(const string &t) { return t == ";" || t == "(" || t == ")" || t == "{" || t == "}" || t == "," || t == "[" || t == "]" || t == ":"; }
bool isCompOp(const string &t) { return t == "==" || t == "!=" || t == "<" || t == ">" || t == "<=" || t == ">="; }
bool isLogicalOp(const string &t) { return t == "&&" || t == "⏸" || t == "❗"; }
bool isTernary(const string &t) { return t == "❔"; }
bool isKeyword(const string &t) { return t == "if" || t == "else" || t == "while" || t == "for" || t == "return"; }

bool isIdentifier(const string &t)
{
    if (t.empty())
        return false;
    char first = t[0];
    if (!isalpha((unsigned char)first) && first != '_')
        return false;
    for (char c : t)
        if (!isalnum((unsigned char)c) && c != '_')
            return false;
    if (isKeyword(t))
        return false;
    if (isBoolean(t))
        return false;
    return true;
}

// ============================================================
//  EMOJI DIGITS
// ============================================================
static const string EMOJI_DIGITS[] = {
    "0️⃣", "1️⃣", "2️⃣", "3️⃣", "4️⃣",
    "5️⃣", "6️⃣", "7️⃣", "8️⃣", "9️⃣"};
static const int EMOJI_DIGITS_COUNT = 10;

// Some platforms encode keycap emoji as:  ASCII-digit + U+FE0F + U+20E3
// i.e. bytes:  (0x30+d)  EF B8 8F  E2 83 A3
// Returns true if position i is the start of such a sequence,
// and fills outDigit with '0'..'9', outLen with byte-length consumed.
static bool matchKeycapAlt(const string &s, size_t i,
                           char &outDigit, size_t &outLen)
{
    if (i >= s.size())
        return false;
    unsigned char b0 = (unsigned char)s[i];
    if (b0 < 0x30 || b0 > 0x39)
        return false; // not '0'..'9'
    // Check for U+FE0F (EF B8 8F) followed by U+20E3 (E2 83 A3)  — 7 bytes total
    if (i + 6 < s.size() && // i+6 is last index needed, must be < size
        (unsigned char)s[i + 1] == 0xEF && (unsigned char)s[i + 2] == 0xB8 &&
        (unsigned char)s[i + 3] == 0x8F &&
        (unsigned char)s[i + 4] == 0xE2 && (unsigned char)s[i + 5] == 0x83 &&
        (unsigned char)s[i + 6] == 0xA3)
    {
        outDigit = (char)b0;
        outLen = 7;
        return true;
    }
    // Check for just U+20E3 (E2 83 A3) without VS16  — 4 bytes total
    if (i + 3 < s.size() && // i+3 is last index needed
        (unsigned char)s[i + 1] == 0xE2 && (unsigned char)s[i + 2] == 0x83 &&
        (unsigned char)s[i + 3] == 0xA3)
    {
        outDigit = (char)b0;
        outLen = 4;
        return true;
    }
    return false;
}

int countEmojiDigits(const string &s)
{
    int count = 0;
    size_t i = 0;
    while (i < s.size())
    {
        bool matched = false;
        for (int d = 0; d < EMOJI_DIGITS_COUNT; d++)
        {
            const string &dg = EMOJI_DIGITS[d];
            if (s.substr(i, dg.size()) == dg)
            {
                count++;
                i += dg.size();
                matched = true;
                break;
            }
        }
        if (!matched)
            i++;
    }
    return count;
}

string emojiNumToPlain(const string &s)
{
    static const pair<string, char> digits[] = {
        {"0️⃣", '0'}, {"1️⃣", '1'}, {"2️⃣", '2'}, {"3️⃣", '3'}, {"4️⃣", '4'}, {"5️⃣", '5'}, {"6️⃣", '6'}, {"7️⃣", '7'}, {"8️⃣", '8'}, {"9️⃣", '9'}, {".", '.'}};
    string result;
    size_t i = 0;
    while (i < s.size())
    {
        bool matched = false;
        for (auto &pr : digits)
        {
            if (s.substr(i, pr.first.size()) == pr.first)
            {
                result += pr.second;
                i += pr.first.size();
                matched = true;
                break;
            }
        }
        if (!matched)
            i++;
    }
    return result;
}

bool hasDecimalPoint(const string &s) { return s.find('.') != string::npos; }

// ============================================================
//  TYPE-COMPATIBILITY
// ============================================================
string dtypeName(const string &d)
{
    if (d == "🔢")
        return "int (🔢)";
    if (d == "💯")
        return "float (💯)";
    if (d == "🔠")
        return "string (🔠)";
    if (d == "🔡")
        return "char (🔡)";
    if (d == "🏁")
        return "bool (🏁)";
    if (d == "⛓")
        return "array (⛓)";
    return d;
}

string literalKindName(const string &tt)
{
    if (tt == "NUMBER")
        return "a number";
    if (tt == "STRING_LITERAL")
        return "a string literal";
    if (tt == "CHAR_LITERAL")
        return "a char literal";
    if (tt == "BOOL_LITERAL")
        return "a bool literal";
    return tt;
}

bool isValidBoolValue(const Token &t)
{
    if (t.type == "BOOL_LITERAL")
        return true;
    if (t.type == "NUMBER")
    {
        // emoji digits
        string p = emojiNumToPlain(t.value);
        // normal digits 1/0
        if (p.empty())
            p = t.value;
        return p == "0" || p == "1";
    }
    return false;
}

string checkTypeCompatibility(const string &dtype,
                              const vector<Token> &toks,
                              size_t exprStart, size_t exprEnd)
{
    for (size_t i = exprStart; i < exprEnd && i < toks.size(); i++)
    {
        const Token &t = toks[i];
        const string &tt = t.type;
        if (dtype == "🔢")
        {
            if (tt == "NUMBER" && hasDecimalPoint(t.value))
                return "Type mismatch: int (🔢) cannot hold float '" + t.value + "'. Use 💯.";
            if (tt == "STRING_LITERAL" || tt == "CHAR_LITERAL" || tt == "BOOL_LITERAL")
                return "Type mismatch: int (🔢) cannot hold " + literalKindName(tt) + " ('" + t.value + "')";
        }
        else if (dtype == "💯")
        {
            if (tt == "STRING_LITERAL" || tt == "CHAR_LITERAL" || tt == "BOOL_LITERAL")
                return "Type mismatch: float (💯) cannot hold " + literalKindName(tt) + " ('" + t.value + "')";
        }
        else if (dtype == "🔠")
        {
            if (tt == "NUMBER" || tt == "CHAR_LITERAL" || tt == "BOOL_LITERAL")
                return "Type mismatch: string (🔠) cannot hold " + literalKindName(tt) + " ('" + t.value + "')";
        }
        else if (dtype == "🔡")
        {
            if (tt == "NUMBER" || tt == "STRING_LITERAL" || tt == "BOOL_LITERAL")
                return "Type mismatch: char (🔡) cannot hold " + literalKindName(tt) + " ('" + t.value + "')";
        }
        else if (dtype == "🏁")
        {
            if (!isValidBoolValue(t) &&
                (tt == "NUMBER" || tt == "BOOL_LITERAL"))
                return "Type mismatch: bool (🏁) only accepts true/false or 0/1, got '" + t.value + "'";
            if (tt == "STRING_LITERAL" || tt == "CHAR_LITERAL")
                return "Type mismatch: bool (🏁) cannot hold " + literalKindName(tt) + " ('" + t.value + "')";
        }
    }
    return "";
}

// ============================================================
//  TOKENIZER
// ============================================================
vector<Token> tokenize(const string &line)
{
    vector<Token> tokens;
    size_t i = 0;

    // Helper: skip invisible Unicode combining/variation bytes that can appear
    // after emoji digits.  Sequences we skip:
    //   U+FE0F  Variation Selector-16  → UTF-8: EF B8 8F
    //   U+20E3  Combining Enclosing Keycap → UTF-8: E2 83 A3
    //   U+FE0E  Variation Selector-15  → UTF-8: EF B8 8E
    // Skip stray invisible combining/variation-selector bytes
    // (can appear after emoji digits due to OS/keyboard differences)
    auto skipInvisible = [&]()
    {
        while (i < line.size())
        {
            // EF B8 8F  (U+FE0F)
            if (i + 2 < line.size() &&
                (unsigned char)line[i] == 0xEF &&
                (unsigned char)line[i + 1] == 0xB8 &&
                ((unsigned char)line[i + 2] == 0x8F || (unsigned char)line[i + 2] == 0x8E))
            {
                i += 3;
                continue;
            }
            // E2 83 A3  (U+20E3)
            if (i + 2 < line.size() &&
                (unsigned char)line[i] == 0xE2 &&
                (unsigned char)line[i + 1] == 0x83 &&
                (unsigned char)line[i + 2] == 0xA3)
            {
                i += 3;
                continue;
            }
            break;
        }
    };

    while (i < line.size())
    {
        skipInvisible();
        if (i >= line.size())
            break;

        // whitespace
        if (isspace((unsigned char)line[i]))
        {
            i++;
            continue;
        }

        // string literal
        if (line[i] == '"')
        {
            string str = "\"";
            i++;
            while (i < line.size() && line[i] != '"')
                str += line[i++];
            if (i < line.size())
                str += "\"";
            tokens.push_back({"STRING_LITERAL", str});
            i++;
            continue;
        }

        // char literal
        if (line[i] == '\'')
        {
            string ch = "'";
            i++;
            if (i < line.size())
                ch += line[i++];
            if (i < line.size() && line[i] == '\'')
                ch += "'";
            tokens.push_back({"CHAR_LITERAL", ch});
            i++;
            continue;
        }

        // two-char operators — must come before single-char checks
        if (i + 1 < line.size())
        {
            string two = string(1, line[i]) + string(1, line[i + 1]);
            if (two == "==" || two == "!=" || two == "<=" || two == ">=")
            {
                tokens.push_back({"COMPARISON_OP", two});
                i += 2;
                continue;
            }
            if (two == "&&")
            {
                tokens.push_back({"LOGICAL_OP", two});
                i += 2;
                continue;
            }
            // FIX #1: ++ and -- as INC_OP so the for-update parser can handle them
            if (two == "++" || two == "--")
            {
                tokens.push_back({"INC_OP", two});
                i += 2;
                continue;
            }
        }

        // single '=' (assignment / initialisation)
        if (line[i] == '=')
        {
            tokens.push_back({"OPERATOR", "="});
            i++;
            continue;
        }

        // single '<' '>'
        if (line[i] == '<' || line[i] == '>')
        {
            tokens.push_back({"COMPARISON_OP", string(1, line[i])});
            i++;
            continue;
        }

        // '!' (standalone logical not)
        if (line[i] == '!')
        {
            tokens.push_back({"LOGICAL_OP", "!"});
            i++;
            continue;
        }

        // structural symbols
        {
            string oc(1, line[i]);
            if (isSymbol(oc))
            {
                tokens.push_back({"SYMBOL", oc});
                i++;
                continue;
            }
        }

        // FIX #3: plain ASCII digit OR emoji digit sequence → NUMBER token
        // Handles three encodings of keycap emoji:
        //   (a) Standard:  full multi-byte emoji  e.g. "1️⃣" as stored in EMOJI_DIGITS[]
        //   (b) Alt:       ASCII-digit + U+FE0F + U+20E3  (some OS keyboards)
        //   (c) Pure ASCII: just '0'..'9'
        {
            // Check for any digit start (standard emoji, alt encoding, or ASCII)
            bool isDigitStart = false;
            for (int d = 0; d < EMOJI_DIGITS_COUNT && !isDigitStart; d++)
                if (line.substr(i, EMOJI_DIGITS[d].size()) == EMOJI_DIGITS[d])
                    isDigitStart = true;
            char altCh;
            size_t altLen;
            if (!isDigitStart && matchKeycapAlt(line, i, altCh, altLen))
                isDigitStart = true;
            if (!isDigitStart && isdigit((unsigned char)line[i]))
                isDigitStart = true;

            if (isDigitStart)
            {
                string number;
                while (i < line.size())
                {
                    // skip stray invisible bytes between digits
                    skipInvisible();
                    if (i >= line.size())
                        break;

                    bool matched = false;
                    // try standard emoji digit
                    for (int d = 0; d < EMOJI_DIGITS_COUNT && !matched; d++)
                    {
                        const string &dg = EMOJI_DIGITS[d];
                        if (line.substr(i, dg.size()) == dg)
                        {
                            number += dg;
                            i += dg.size();
                            matched = true;
                        }
                    }
                    // try alt keycap encoding  (ASCII + VS16 + combining-keycap)
                    if (!matched)
                    {
                        char aC;
                        size_t aL;
                        if (matchKeycapAlt(line, i, aC, aL))
                        {
                            // store as the standard emoji digit for consistency
                            int d = aC - '0';
                            number += EMOJI_DIGITS[d];
                            i += aL;
                            matched = true;
                        }
                    }
                    // decimal point
                    if (!matched && line[i] == '.')
                    {
                        number += '.';
                        i++;
                        matched = true;
                    }
                    // plain ASCII digit
                    if (!matched && isdigit((unsigned char)line[i]))
                    {
                        number += line[i++];
                        matched = true;
                    }
                    if (!matched)
                        break;
                }
                tokens.push_back({"NUMBER", number});
                continue;
            }
        }

        // word / emoji keyword token
        {
            string current;
            while (i < line.size() && !isspace((unsigned char)line[i]))
            {
                // skip invisible bytes inside word tokens too
                {
                    size_t before = i;
                    skipInvisible();
                    if (i >= line.size())
                        break;
                    if (i != before)
                        continue; // bytes were skipped, re-check
                }
                char c = line[i];
                // stop at ASCII structural chars
                if (c == ';' || c == '(' || c == ')' || c == '{' || c == '}' || c == ',' ||
                    c == '[' || c == ']' || c == ':' || c == '=' || c == '<' || c == '>' || c == '!')
                    break;
                // stop at ++ / --
                if (i + 1 < line.size())
                {
                    string two = string(1, c) + string(1, line[i + 1]);
                    if (two == "++" || two == "--")
                        break;
                }
                // stop at plain ASCII digit (but also check it's not a keycap alt)
                if (isdigit((unsigned char)c))
                    break;
                // stop at emoji digit start (standard encoding)
                bool stop = false;
                for (int d = 0; d < EMOJI_DIGITS_COUNT; d++)
                    if (line.substr(i, EMOJI_DIGITS[d].size()) == EMOJI_DIGITS[d])
                    {
                        stop = true;
                        break;
                    }
                // stop at emoji digit start (alt keycap encoding)
                if (!stop)
                {
                    char aC;
                    size_t aL;
                    if (matchKeycapAlt(line, i, aC, aL))
                        stop = true;
                }
                if (stop)
                    break;
                // consume one full UTF-8 code-point (not just one byte)
                unsigned char uc = (unsigned char)line[i];
                int cpLen = 1;
                if ((uc & 0xF8) == 0xF0)
                    cpLen = 4;
                else if ((uc & 0xF0) == 0xE0)
                    cpLen = 3;
                else if ((uc & 0xE0) == 0xC0)
                    cpLen = 2;
                for (int b = 0; b < cpLen && i < line.size(); b++)
                    current += line[i++];
            }
            if (current.empty())
            {
                i++;
                continue;
            }

            if (isDataType(current))
                tokens.push_back({"DATATYPE", current});
            else if (current == "➕" || current == "➖" ||
                     current == "✖" || current == "➗")
                tokens.push_back({"OPERATOR", current});
            else if (current == "❗" || current == "⏸")
                tokens.push_back({"LOGICAL_OP", current});
            else if (current == "❔")
                tokens.push_back({"TERNARY_OP", current});
            else if (current == "📢" || current == "🎧")
                tokens.push_back({"KEYWORD", current});
            else if (isBoolean(current))
                tokens.push_back({"BOOL_LITERAL", current});
            else if (isKeyword(current))
                tokens.push_back({"KEYWORD", current});
            else if (isIdentifier(current))
                tokens.push_back({"IDENTIFIER", current});
            else
                tokens.push_back({"UNKNOWN", current});
        }
    }
    return tokens;
}

// ============================================================
//  RECURSIVE-DESCENT PARSER
// ============================================================

struct Parser
{
    const vector<Token> &toks;
    size_t pos;
    vector<string> errors;

    Parser(const vector<Token> &t) : toks(t), pos(0) {}

    bool atEnd() const { return pos >= toks.size(); }
    Token peek(int off = 0) const
    {
        size_t p = (size_t)((int)pos + off);
        return (p < toks.size()) ? toks[p] : Token{"EOF", ""};
    }
    Token advance()
    {
        Token t = peek();
        if (!atEnd())
            pos++;
        return t;
    }

    bool check(const string &type, const string &val = "") const
    {
        if (atEnd())
            return false;
        return toks[pos].type == type && (val.empty() || toks[pos].value == val);
    }
    bool match(const string &type, const string &val = "")
    {
        if (check(type, val))
        {
            advance();
            return true;
        }
        return false;
    }

    bool expect(const string &type, const string &val, const string &msg)
    {
        if (match(type, val))
            return true;
        errors.push_back(msg + " (got '" + peek().value + "' [" + peek().type + "])");
        return false;
    }

    // ─── expression layers ────────────────────────────────────
    bool parsePrimary()
    {
        if (atEnd())
        {
            errors.push_back("Expected expression but reached end of input");
            return false;
        }
        string tp = peek().type, vl = peek().value;

        if (tp == "NUMBER" || tp == "STRING_LITERAL" || tp == "CHAR_LITERAL" || tp == "BOOL_LITERAL")
        {
            advance();
            return true;
        }

        if (tp == "SYMBOL" && vl == "[")
        {
            advance(); // '['
            if (!atEnd() && !(peek().type == "SYMBOL" && peek().value == "]"))
            {
                if (!parseExpression())
                    return false;
                while (!atEnd() && peek().type == "SYMBOL" && peek().value == ",")
                {
                    advance();
                    if (!parseExpression())
                        return false;
                }
            }
            if (!expect("SYMBOL", "]", "Expected ']' to close array literal"))
                return false;
            return true;
        }

        if (tp == "IDENTIFIER")
        {
            advance();
            // function call: IDENTIFIER '(' argList ')'
            if (!atEnd() && peek().type == "SYMBOL" && peek().value == "(")
            {
                advance(); // '('
                if (!atEnd() && !(peek().type == "SYMBOL" && peek().value == ")"))
                {
                    if (!parseExpression())
                        return false;
                    while (!atEnd() && peek().type == "SYMBOL" && peek().value == ",")
                    {
                        advance();
                        if (!parseExpression())
                            return false;
                    }
                }
                if (!expect("SYMBOL", ")", "Expected ')' after function arguments"))
                    return false;
            }
            // postfix ++ / --  (FIX #1 — consume so they don't confuse higher layers)
            if (!atEnd() && peek().type == "INC_OP")
                advance();
            return true;
        }

        if (tp == "SYMBOL" && vl == "(")
        {
            advance();
            if (!parseExpression())
                return false;
            return expect("SYMBOL", ")", "Expected ')' after grouped expression");
        }

        if (tp == "UNKNOWN")
        {
            errors.push_back("Invalid token '" + vl + "'");
            advance();
            return false;
        }

        errors.push_back("Unexpected token '" + vl + "' [" + tp + "] in expression");
        return false;
    }

    bool parseUnary()
    {
        // prefix ++ / --
        if (!atEnd() && peek().type == "INC_OP")
        {
            advance();
            return parseUnary();
        }
        if ((check("LOGICAL_OP", "❗") || check("LOGICAL_OP", "!")))
        {
            advance();
            return parseUnary();
        }
        return parsePrimary();
    }

    bool parseBin(bool (Parser::*next)(), const string &type,
                  initializer_list<const char *> ops)
    {
        if (!(this->*next)())
            return false;
        while (!atEnd() && peek().type == type)
        {
            bool found = false;
            for (auto o : ops)
                if (peek().value == o)
                {
                    found = true;
                    break;
                }
            if (!found)
                break;
            Token op = advance();
            if (atEnd() || (peek().type == "SYMBOL" && (peek().value == ";" || peek().value == ")" || peek().value == ",")))
            {
                errors.push_back("Operator '" + op.value + "' missing right-hand operand");
                return false;
            }
            if (!(this->*next)())
                return false;
        }
        return true;
    }

    bool parseMulDiv() { return parseBin(&Parser::parseUnary, "OPERATOR", {"✖", "➗"}); }
    bool parseAddSub() { return parseBin(&Parser::parseMulDiv, "OPERATOR", {"➕", "➖"}); }
    bool parseComparison() { return parseBin(&Parser::parseAddSub, "COMPARISON_OP", {"<", ">", "<=", ">="}); }
    bool parseEquality() { return parseBin(&Parser::parseComparison, "COMPARISON_OP", {"==", "!="}); }
    bool parseLogAnd() { return parseBin(&Parser::parseEquality, "LOGICAL_OP", {"&&"}); }
    bool parseLogOr() { return parseBin(&Parser::parseLogAnd, "LOGICAL_OP", {"⏸"}); }

    bool parseTernary()
    {
        if (!parseLogOr())
            return false;
        if (!atEnd() && peek().type == "TERNARY_OP")
        {
            advance();
            if (!parseExpression())
            {
                errors.push_back("Expected 'then' expr after ❔");
                return false;
            }
            if (!expect("SYMBOL", ":", "Expected ':' in ternary"))
                return false;
            if (!parseExpression())
            {
                errors.push_back("Expected 'else' expr after ':'");
                return false;
            }
        }
        return true;
    }

    bool parseExpression() { return parseTernary(); }

    // ─── block ─────────────────────────────────────────────────
    vector<SyntaxResult> parseBlock()
    {
        vector<SyntaxResult> results;
        expect("SYMBOL", "{", "Expected '{' to open block");
        while (!atEnd() && !(peek().type == "SYMBOL" && peek().value == "}"))
        {
            size_t before = pos;
            errors.clear();
            results.push_back(parseStatement());
            if (pos == before)
                advance();
        }
        expect("SYMBOL", "}", "Expected '}' to close block");
        return results;
    }

    // ─── varDecl ───────────────────────────────────────────────
    SyntaxResult parseVarDecl()
    {
        size_t dtPos = pos;
        advance();
        string dtype = toks[dtPos].value;

        if (!check("IDENTIFIER", ""))
        {
            string got = peek().value;
            if (peek().type == "UNKNOWN" || peek().type == "NUMBER")
                return {false, "Variable Declaration",
                        "Invalid identifier '" + got + "': names must start with a letter or '_'"};
            return {false, "Variable Declaration",
                    "Expected identifier after " + dtypeName(dtype) + ", got '" + got + "'"};
        }
        string iname = peek().value;
        advance();

        string typeErr;
        if (match("OPERATOR", "="))
        {
            size_t exprStart = pos;
            if (!parseExpression())
                return {false, "Variable Declaration",
                        errors.empty() ? "Invalid initialiser expression" : errors.back()};
            typeErr = checkTypeCompatibility(dtype, toks, exprStart, pos);
        }

        if (!expect("SYMBOL", ";", "Expected ';' at end of declaration"))
            return {false, "Variable Declaration", errors.empty() ? "Missing ';'" : errors.back()};

        if (!typeErr.empty())
            return {false, "Variable Declaration", typeErr};

        return {true, "Variable Declaration", dtypeName(dtype) + " " + iname + " = <expr> ;"};
    }

    // ─── assignStmt ────────────────────────────────────────────
    SyntaxResult parseAssign()
    {
        string iname = peek().value;
        advance();
        advance(); // id, '='
        if (!parseExpression())
            return {false, "Assignment", errors.empty() ? "Invalid expression" : errors.back()};
        if (!expect("SYMBOL", ";", "Expected ';' after assignment"))
            return {false, "Assignment", errors.empty() ? "Missing ';'" : errors.back()};
        return {true, "Assignment", iname + " = <expr> ;"};
    }

    // ─── printStmt ─────────────────────────────────────────────
    SyntaxResult parsePrint()
    {
        advance();
        if (!expect("SYMBOL", "(", "Expected '(' after 📢"))
            return {false, "Print Statement", errors.empty() ? "Missing '('" : errors.back()};
        if (!parseExpression())
            return {false, "Print Statement", errors.empty() ? "Invalid expression" : errors.back()};
        if (!expect("SYMBOL", ")", "Expected ')' in 📢"))
            return {false, "Print Statement", errors.empty() ? "Missing ')'" : errors.back()};
        if (!expect("SYMBOL", ";", "Expected ';' after 📢"))
            return {false, "Print Statement", errors.empty() ? "Missing ';'" : errors.back()};
        return {true, "Print Statement", "📢 ( <expr> ) ;"};
    }

    // ─── inputStmt ─────────────────────────────────────────────
    SyntaxResult parseInput()
    {
        advance();
        if (!expect("SYMBOL", "(", "Expected '(' after 🎧"))
            return {false, "Input Statement", errors.empty() ? "Missing '('" : errors.back()};
        if (!check("IDENTIFIER", ""))
            return {false, "Input Statement",
                    "Expected identifier inside 🎧(...), got '" + peek().value + "'"};
        string iname = peek().value;
        advance();
        if (!expect("SYMBOL", ")", "Expected ')' in 🎧"))
            return {false, "Input Statement", errors.empty() ? "Missing ')'" : errors.back()};
        if (!expect("SYMBOL", ";", "Expected ';' after 🎧"))
            return {false, "Input Statement", errors.empty() ? "Missing ';'" : errors.back()};
        return {true, "Input Statement", "🎧 ( " + iname + " ) ;"};
    }

    // ─── returnStmt ────────────────────────────────────────────
    SyntaxResult parseReturnStmt()
    {
        advance(); // 'return'
        if (!atEnd() && !(peek().type == "SYMBOL" && peek().value == ";"))
            if (!parseExpression())
                return {false, "Return Statement", errors.empty() ? "Invalid return expression" : errors.back()};
        if (!expect("SYMBOL", ";", "Expected ';' after return"))
            return {false, "Return Statement", errors.empty() ? "Missing ';'" : errors.back()};
        return {true, "Return Statement", "return <expr> ;"};
    }

    // ─── ifStmt ────────────────────────────────────────────────
    SyntaxResult parseIfStmt()
    {
        advance(); // 'if'
        if (!expect("SYMBOL", "(", "Expected '(' after 'if'"))
            return {false, "If Statement", errors.empty() ? "Missing '('" : errors.back()};
        if (!parseExpression())
            return {false, "If Statement", errors.empty() ? "Invalid condition" : errors.back()};
        if (!expect("SYMBOL", ")", "Expected ')' after if-condition"))
            return {false, "If Statement", errors.empty() ? "Missing ')'" : errors.back()};
        parseBlock();
        string detail = "if ( <expr> ) { ... }";
        if (!atEnd() && peek().type == "KEYWORD" && peek().value == "else")
        {
            advance();
            parseBlock();
            detail += " else { ... }";
        }
        return {true, "If Statement", detail};
    }

    // ─── whileStmt ─────────────────────────────────────────────
    SyntaxResult parseWhileStmt()
    {
        advance(); // 'while'
        if (!expect("SYMBOL", "(", "Expected '(' after 'while'"))
            return {false, "While Statement", errors.empty() ? "Missing '('" : errors.back()};
        if (!parseExpression())
            return {false, "While Statement", errors.empty() ? "Invalid condition" : errors.back()};
        if (!expect("SYMBOL", ")", "Expected ')' after while-condition"))
            return {false, "While Statement", errors.empty() ? "Missing ')'" : errors.back()};
        parseBlock();
        return {true, "While Statement", "while ( <expr> ) { ... }"};
    }

    // ─── forStmt ───────────────────────────────────────────────
    SyntaxResult parseForStmt()
    {
        advance(); // 'for'
        if (!expect("SYMBOL", "(", "Expected '(' after 'for'"))
            return {false, "For Statement", errors.empty() ? "Missing '('" : errors.back()};

        // init clause
        if (!atEnd() && peek().type == "SYMBOL" && peek().value == ";")
            advance(); // empty init
        else if (!atEnd() && peek().type == "DATATYPE")
        {
            SyntaxResult r = parseVarDecl();
            if (!r.valid)
                return {false, "For Statement", "Init error: " + r.detail};
        }
        else if (!atEnd() && peek().type == "IDENTIFIER" &&
                 peek(1).type == "OPERATOR" && peek(1).value == "=")
        {
            SyntaxResult r = parseAssign();
            if (!r.valid)
                return {false, "For Statement", "Init error: " + r.detail};
        }
        else
            return {false, "For Statement", "Expected var-decl, assignment, or ';' in for-init"};

        // condition clause (optional)
        if (!atEnd() && !(peek().type == "SYMBOL" && peek().value == ";"))
            if (!parseExpression())
                return {false, "For Statement", errors.empty() ? "Invalid for-condition" : errors.back()};
        if (!expect("SYMBOL", ";", "Expected ';' after for-condition"))
            return {false, "For Statement", errors.empty() ? "Missing ';' after for-condition" : errors.back()};

        if (!atEnd() && !(peek().type == "SYMBOL" && peek().value == ")"))
        {
            // id++ or id--
            if (peek().type == "IDENTIFIER" && peek(1).type == "INC_OP")
            {
                advance();
                advance(); // consume id and ++/--
            }
            // ++id or --id
            else if (peek().type == "INC_OP")
            {
                advance(); // consume ++/--
                if (!atEnd() && peek().type == "IDENTIFIER")
                    advance();
            }
            // id = expr
            else if (peek().type == "IDENTIFIER" && peek(1).type == "OPERATOR" && peek(1).value == "=")
            {
                advance();
                advance(); // consume id and '='
                if (!parseExpression())
                    return {false, "For Statement", errors.empty() ? "Invalid for-update" : errors.back()};
            }
            // plain expression
            else
            {
                if (!parseExpression())
                    return {false, "For Statement", errors.empty() ? "Invalid for-update" : errors.back()};
            }
        }

        if (!expect("SYMBOL", ")", "Expected ')' after for-clauses"))
            return {false, "For Statement", errors.empty() ? "Missing ')'" : errors.back()};

        parseBlock();
        return {true, "For Statement", "for ( init ; cond ; update ) { ... }"};
    }

    // ─── funcDecl ──────────────────────────────────────────────
    SyntaxResult parseFuncDecl()
    {
        size_t dtPos = pos;
        advance();
        string retType = toks[dtPos].value;

        if (!check("IDENTIFIER", ""))
            return {false, "Function Declaration",
                    "Expected function name after " + dtypeName(retType) + ", got '" + peek().value + "'"};
        string fname = peek().value;
        advance();
        advance(); // consume confirmed '('

        // parameter list
        string paramStr;
        if (!atEnd() && !(peek().type == "SYMBOL" && peek().value == ")"))
        {
            if (!check("DATATYPE", ""))
                return {false, "Function Declaration",
                        "Expected datatype in parameter list, got '" + peek().value + "'"};
            string pt = peek().value;
            advance();
            if (!check("IDENTIFIER", ""))
                return {false, "Function Declaration",
                        "Expected parameter name after " + dtypeName(pt) + ", got '" + peek().value + "'"};
            paramStr += dtypeName(pt) + " " + peek().value;
            advance();

            while (!atEnd() && peek().type == "SYMBOL" && peek().value == ",")
            {
                advance(); // ','
                if (!check("DATATYPE", ""))
                    return {false, "Function Declaration",
                            "Expected datatype after ',' in params, got '" + peek().value + "'"};
                pt = peek().value;
                advance();
                if (!check("IDENTIFIER", ""))
                    return {false, "Function Declaration",
                            "Expected param name after " + dtypeName(pt) + ", got '" + peek().value + "'"};
                paramStr += ", " + dtypeName(pt) + " " + peek().value;
                advance();
            }
        }

        if (!expect("SYMBOL", ")", "Expected ')' to close parameter list"))
            return {false, "Function Declaration", errors.empty() ? "Missing ')'" : errors.back()};

        parseBlock();
        return {true, "Function Declaration", dtypeName(retType) + " " + fname + "(" + paramStr + ") { ... }"};
    }

    // ─── exprStmt ──────────────────────────────────────────────
    bool isValidExprStart()
    {
        if (atEnd())
            return false;
        const string &tp = peek().type, &vl = peek().value;
        if (tp == "NUMBER" || tp == "STRING_LITERAL" || tp == "CHAR_LITERAL" ||
            tp == "BOOL_LITERAL" || tp == "IDENTIFIER")
            return true;
        if (tp == "SYMBOL" && vl == "(")
            return true;
        if (tp == "SYMBOL" && vl == "[")
            return true;
        if (tp == "INC_OP")
            return true;
        if (tp == "LOGICAL_OP" && (vl == "❗" || vl == "!"))
            return true;
        return false;
    }

    SyntaxResult parseExprStmt()
    {
        if (!isValidExprStart())
            return {false, "Expression Statement",
                    "Invalid statement — unexpected token '" + peek().value +
                        "'. Did you forget a keyword or operator?"};

        size_t startPos = pos;
        if (!parseExpression())
            return {false, "Expression Statement", errors.empty() ? "Invalid expression" : errors.back()};

        // Reject bare identifier / (identifier) with no operator
        size_t consumed = pos - startPos;
        bool bare = false;
        if (consumed == 1 && toks[startPos].type == "IDENTIFIER")
            bare = true;
        if (consumed == 3 &&
            toks[startPos].type == "SYMBOL" && toks[startPos].value == "(" &&
            toks[startPos + 1].type == "IDENTIFIER" &&
            toks[startPos + 2].type == "SYMBOL" && toks[startPos + 2].value == ")")
            bare = true;

        if (bare)
        {
            string name = (toks[startPos].type == "IDENTIFIER")
                              ? toks[startPos].value
                              : toks[startPos + 1].value;
            expect("SYMBOL", ";", "Expected ';'");
            return {false, "Expression Statement",
                    "'" + name + "' used as a standalone statement — did you mean a declaration or call?"};
        }

        if (!expect("SYMBOL", ";", "Expected ';' after expression"))
            return {false, "Expression Statement", errors.empty() ? "Missing ';'" : errors.back()};
        return {true, "Expression Statement", "<expr> ;"};
    }

    // ─── dispatcher ────────────────────────────────────────────
    SyntaxResult parseStatement()
    {
        if (atEnd())
            return {false, "Statement", "Empty input"};
        Token t = peek();

        // func decl: DATATYPE IDENTIFIER '(' lookahead
        if (t.type == "DATATYPE" &&
            peek(1).type == "IDENTIFIER" &&
            peek(2).type == "SYMBOL" && peek(2).value == "(")
            return parseFuncDecl();

        if (t.type == "DATATYPE")
            return parseVarDecl();
        if (t.type == "KEYWORD" && t.value == "📢")
            return parsePrint();
        if (t.type == "KEYWORD" && t.value == "🎧")
            return parseInput();
        if (t.type == "KEYWORD" && t.value == "if")
            return parseIfStmt();
        if (t.type == "KEYWORD" && t.value == "while")
            return parseWhileStmt();
        if (t.type == "KEYWORD" && t.value == "for")
            return parseForStmt();
        if (t.type == "KEYWORD" && t.value == "return")
            return parseReturnStmt();
        if (t.type == "IDENTIFIER" &&
            peek(1).type == "OPERATOR" && peek(1).value == "=")
            return parseAssign();
        if (t.type == "UNKNOWN")
            return {false, "Statement", "Illegal token '" + t.value + "'"};

        return parseExprStmt();
    }

    vector<SyntaxResult> parseAll()
    {
        vector<SyntaxResult> results;
        while (!atEnd())
        {
            size_t before = pos;
            errors.clear();
            results.push_back(parseStatement());
            if (pos == before)
                advance();
        }
        return results;
    }
};

vector<SyntaxResult> analyze(const vector<Token> &tokens)
{
    if (tokens.empty())
        return {{false, "Program", "No tokens to analyze"}};
    return Parser(tokens).parseAll();
}

// ============================================================
//  SPACE-PRESERVING SPLIT
// ============================================================
vector<string> splitPreserveSpaces(const string &text)
{
    vector<string> result;
    string current;
    for (char c : text)
    {
        if (c == ' ')
        {
            if (!current.empty())
            {
                result.push_back(current);
                current.clear();
            }
            result.push_back(" ");
        }
        else
            current += c;
    }
    if (!current.empty())
        result.push_back(current);
    return result;
}

// ============================================================
//  MAIN
// ============================================================
int main()
{
    const int W = 1100, H = 680;
    const int MARGIN = 8, TITLE_H = 36;
    const int INPUT_Y = TITLE_H + 2, INPUT_H = 50;
    const int HINT_Y = INPUT_Y + INPUT_H + 3, HINT_H = 14;
    const int PANEL_Y = HINT_Y + HINT_H + 5;
    const int PANEL_H = H - PANEL_Y - MARGIN;
    const int HDR_H = 28, PAD = 10;
    const int BTN_W = 296;
    const int TOK_X = MARGIN + BTN_W + MARGIN, TOK_W = 356;
    const int SYN_X = TOK_X + TOK_W + MARGIN, SYN_W = W - SYN_X - MARGIN;
    const int BX0 = MARGIN, BW = 44, BH = 28, BGAP = 4;

    InitWindow(W, H, "Emoji Language Lexer and Syntax Analyzer");
    SetTargetFPS(60);

    Texture2D bg = LoadTexture("src/assets/blah.png");
    Texture2D texInt = LoadTexture("src/assets/int.png");
    Texture2D texPrint = LoadTexture("src/assets/print.png");
    Texture2D texInput = LoadTexture("src/assets/input.png");
    Texture2D texPlus = LoadTexture("src/assets/plus.png");
    Texture2D texMinus = LoadTexture("src/assets/minus.png");
    Texture2D texMul = LoadTexture("src/assets/mul.png");
    Texture2D texZero = LoadTexture("src/assets/zero.png");
    Texture2D texDiv = LoadTexture("src/assets/div.png");
    Texture2D texOne = LoadTexture("src/assets/one.png");
    Texture2D texTwo = LoadTexture("src/assets/two.png");
    Texture2D texThree = LoadTexture("src/assets/three.png");
    Texture2D texFour = LoadTexture("src/assets/four.png");
    Texture2D texFive = LoadTexture("src/assets/five.png");
    Texture2D texSix = LoadTexture("src/assets/six.png");
    Texture2D texSeven = LoadTexture("src/assets/seven.png");
    Texture2D texEight = LoadTexture("src/assets/eight.png");
    Texture2D texNine = LoadTexture("src/assets/nine.png");
    Texture2D texString = LoadTexture("src/assets/string.png");
    Texture2D texChar = LoadTexture("src/assets/char.png");
    Texture2D texBool = LoadTexture("src/assets/bool.png");
    Texture2D texNot = LoadTexture("src/assets/not.png");
    Texture2D texOr = LoadTexture("src/assets/or.png");
    Texture2D texArray = LoadTexture("src/assets/array.png");
    Texture2D texFloat = LoadTexture("src/assets/float.png");
    Texture2D texTernary = LoadTexture("src/assets/ternary.png");

    map<string, Texture2D> emojiTex;
    emojiTex["🔢"] = texInt;
    emojiTex["📢"] = texPrint;
    emojiTex["➕"] = texPlus;
    emojiTex["➖"] = texMinus;
    emojiTex["✖"] = texMul;
    emojiTex["➗"] = texDiv;
    emojiTex["0️⃣"] = texZero;
    emojiTex["1️⃣"] = texOne;
    emojiTex["2️⃣"] = texTwo;
    emojiTex["3️⃣"] = texThree;
    emojiTex["4️⃣"] = texFour;
    emojiTex["5️⃣"] = texFive;
    emojiTex["6️⃣"] = texSix;
    emojiTex["7️⃣"] = texSeven;
    emojiTex["8️⃣"] = texEight;
    emojiTex["9️⃣"] = texNine;
    emojiTex["🔠"] = texString;
    emojiTex["🔡"] = texChar;
    emojiTex["🏁"] = texBool;
    emojiTex["💯"] = texFloat;
    emojiTex["⛓"] = texArray;
    emojiTex["❗"] = texNot;
    emojiTex["⏸"] = texOr;
    emojiTex["🎧"] = texInput;
    emojiTex["❔"] = texTernary;

    string inputText;
    vector<Token> tokens;
    vector<SyntaxResult> syntaxResults;
    float cursorTimer = 0;

    const Color PANEL_BG = BEIGE;
    const Color PANEL_SEP = Fade(DARKPURPLE, 0.35f);

    auto drawTokVal = [&](const Token &t, float ox, float oy, int fs, Color col)
    {
        if (emojiTex.count(t.value))
        {
            DrawTextureEx(emojiTex[t.value], {ox, oy}, 0.0f, 0.12f, WHITE);
            return;
        }
        if (t.type == "NUMBER")
        {
            float nx = ox;
            for (size_t i = 0; i < t.value.size();)
            {
                bool m = false;
                for (auto &pr : emojiTex)
                    if (t.value.substr(i, pr.first.size()) == pr.first)
                    {
                        DrawTextureEx(pr.second, {nx, oy}, 0.0f, 0.12f, WHITE);
                        nx += 18;
                        i += pr.first.size();
                        m = true;
                        break;
                    }
                if (!m)
                {
                    // plain ASCII digit or dot
                    string ch(1, t.value[i]);
                    DrawText(ch.c_str(), (int)nx, (int)oy, fs, col);
                    nx += 8;
                    i++;
                }
            }
            return;
        }
        if (t.type == "INC_OP")
        {
            DrawText(t.value.c_str(), (int)ox, (int)oy, fs, col);
            return;
        }
        if (t.type == "STRING_LITERAL")
        {
            float sx = ox;
            for (size_t i = 0; i < t.value.size();)
            {
                bool m = false;
                for (auto &pr : emojiTex)
                    if (t.value.substr(i, pr.first.size()) == pr.first)
                    {
                        DrawTextureEx(pr.second, {sx, oy}, 0.0f, 0.12f, WHITE);
                        sx += 18;
                        i += pr.first.size();
                        m = true;
                        break;
                    }
                if (!m)
                {
                    string ch(1, t.value[i]);
                    DrawText(ch.c_str(), (int)sx, (int)oy, fs, col);
                    sx += 7;
                    i++;
                }
            }
            return;
        }
        DrawText(t.value.c_str(), (int)ox, (int)oy, fs, col);
    };

    auto mkBtn = [&](Rectangle r, Color bg2) -> bool
    {
        DrawRectangleRec(r, bg2);
        return CheckCollisionPointRec(GetMousePosition(), r) && IsMouseButtonPressed(MOUSE_LEFT_BUTTON);
    };
    auto emojiBtn = [&](Rectangle r, Texture2D tex, const string &ins)
    {
        if (mkBtn(r, PINK))
            inputText += ins;
        float sc = 0.13f;
        DrawTextureEx(tex, {r.x + (r.width - tex.width * sc) * 0.5f, r.y + (r.height - tex.height * sc) * 0.5f}, 0.0f, sc, WHITE);
    };
    auto textBtn = [&](Rectangle r, const char *lbl, const string &ins, int fs = 14)
    {
        if (mkBtn(r, PINK))
            inputText += ins;
        int tw = MeasureText(lbl, fs);
        DrawText(lbl, (int)(r.x + (r.width - tw) * 0.5f), (int)(r.y + (r.height - fs) * 0.5f), fs, BLACK);
    };

    while (!WindowShouldClose())
    {
        int key = GetCharPressed();
        while (key > 0)
        {
            if (key >= 32 && key <= 125)
                inputText += (char)key;
            key = GetCharPressed();
        }
        if (IsKeyPressed(KEY_BACKSPACE) && !inputText.empty())
            inputText.pop_back();
        if (IsKeyPressed(KEY_ENTER))
        {
            tokens = tokenize(inputText);
            syntaxResults = analyze(tokens);
        }

        BeginDrawing();
        if (bg.id > 0)
            DrawTexturePro(bg, {0, 0, (float)bg.width, (float)bg.height},
                           {0, 0, (float)W, (float)H}, {0, 0}, 0.0f, WHITE);
        else
            ClearBackground({250, 217, 65, 255});
        DrawRectangle(0, 0, W, H, Fade(BLACK, 0.50f));

        DrawText("Emoji Language Lexer and Syntax Analyzer", MARGIN, 8, 20, PURPLE);

        // input box
        DrawRectangle(MARGIN, INPUT_Y, W - MARGIN * 2, INPUT_H, Fade(BEIGE, 0.92f));
        {
            float x = (float)(MARGIN + 6), y = (float)(INPUT_Y + (INPUT_H - 24) / 2);
            for (auto &w : splitPreserveSpaces(inputText))
            {
                if (w == " ")
                {
                    x += 8;
                    continue;
                }
                if (emojiTex.count(w))
                {
                    DrawTextureEx(emojiTex[w], {x, y}, 0.0f, 0.18f, WHITE);
                    x += 24;
                }
                else
                {
                    DrawText(w.c_str(), (int)x, (int)y, 24, RAYWHITE);
                    x += MeasureText(w.c_str(), 24) + 4;
                }
            }
            cursorTimer += GetFrameTime();
            if (((int)(cursorTimer * 2) % 2) == 0)
                DrawText("|", (int)x, (int)y, 24, RAYWHITE);
        }
        DrawText("ENTER to analyse  |  Supports: init, multi-digit nums, _ident, funcs, for/if/while/return, ++/--",
                 MARGIN, HINT_Y, 10, PINK);

        // button column
        DrawRectangle(MARGIN, PANEL_Y, BTN_W, PANEL_H, Fade(BLACK, 0.18f));
        DrawText("Insert symbol", BX0 + PAD, PANEL_Y + 6, 12, Fade(WHITE, 0.80f));
        int by = PANEL_Y + HDR_H;
        auto rowLbl = [&](const char *l)
        {DrawText(l,BX0+2,by+7,10,Fade(WHITE,0.55f));by+=18; };

        rowLbl("Data types");
        {
            float bx = (float)BX0;
            emojiBtn({bx, (float)by, (float)BW, (float)BH}, texInt, "🔢 ");
            bx += BW + BGAP;
            emojiBtn({bx, (float)by, (float)BW, (float)BH}, texBool, "🏁 ");
            bx += BW + BGAP;
            emojiBtn({bx, (float)by, (float)BW, (float)BH}, texChar, "🔡 ");
            bx += BW + BGAP;
            emojiBtn({bx, (float)by, (float)BW, (float)BH}, texString, "🔠 ");
            bx += BW + BGAP;
            emojiBtn({bx, (float)by, (float)BW, (float)BH}, texFloat, "💯 ");
            bx += BW + BGAP;
            emojiBtn({bx, (float)by, (float)BW, (float)BH}, texArray, "⛓ ");
        }
        by += BH + BGAP + 3;

        rowLbl("Arithmetic");
        {
            float bx = (float)BX0;
            emojiBtn({bx, (float)by, (float)BW, (float)BH}, texPlus, "➕ ");
            bx += BW + BGAP;
            emojiBtn({bx, (float)by, (float)BW, (float)BH}, texMinus, "➖ ");
            bx += BW + BGAP;
            emojiBtn({bx, (float)by, (float)BW, (float)BH}, texMul, "✖ ");
            bx += BW + BGAP;
            emojiBtn({bx, (float)by, (float)BW, (float)BH}, texDiv, "➗ ");
            bx += BW + BGAP;
            textBtn({bx, (float)by, (float)BW, (float)BH}, "=", "= ");
            bx += BW + BGAP;
            textBtn({bx, (float)by, (float)BW, (float)BH}, "++", "++");
        }
        by += BH + BGAP + 3;

        rowLbl("Comparison");
        {
            float bx = (float)BX0;
            textBtn({bx, (float)by, (float)BW, (float)BH}, "==", "== ");
            bx += BW + BGAP;
            textBtn({bx, (float)by, (float)BW, (float)BH}, "!=", "!= ");
            bx += BW + BGAP;
            textBtn({bx, (float)by, (float)BW, (float)BH}, "<", "< ");
            bx += BW + BGAP;
            textBtn({bx, (float)by, (float)BW, (float)BH}, ">", "> ");
            bx += BW + BGAP;
            textBtn({bx, (float)by, (float)BW, (float)BH}, "<=", "<= ");
            bx += BW + BGAP;
            textBtn({bx, (float)by, (float)BW, (float)BH}, ">=", ">= ");
        }
        by += BH + BGAP + 3;

        rowLbl("Logical");
        {
            float bx = (float)BX0;
            emojiBtn({bx, (float)by, (float)BW, (float)BH}, texNot, "❗ ");
            bx += BW + BGAP;
            emojiBtn({bx, (float)by, (float)BW, (float)BH}, texOr, "⏸ ");
            bx += BW + BGAP;
            textBtn({bx, (float)by, (float)BW, (float)BH}, "&&", "&& ");
        }
        by += BH + BGAP + 3;

        rowLbl("Numbers");
        {
            float bx = (float)BX0;
            emojiBtn({bx, (float)by, (float)BW, (float)BH}, texOne, "1️⃣");
            bx += BW + BGAP;
            emojiBtn({bx, (float)by, (float)BW, (float)BH}, texTwo, "2️⃣");
            bx += BW + BGAP;
            emojiBtn({bx, (float)by, (float)BW, (float)BH}, texThree, "3️⃣");
            bx += BW + BGAP;
            emojiBtn({bx, (float)by, (float)BW, (float)BH}, texFour, "4️⃣");
            bx += BW + BGAP;
            emojiBtn({bx, (float)by, (float)BW, (float)BH}, texFive, "5️⃣");
        }
        by += BH + BGAP;
        {
            float bx = (float)BX0;
            emojiBtn({bx, (float)by, (float)BW, (float)BH}, texSix, "6️⃣");
            bx += BW + BGAP;
            emojiBtn({bx, (float)by, (float)BW, (float)BH}, texSeven, "7️⃣");
            bx += BW + BGAP;
            emojiBtn({bx, (float)by, (float)BW, (float)BH}, texEight, "8️⃣");
            bx += BW + BGAP;
            emojiBtn({bx, (float)by, (float)BW, (float)BH}, texNine, "9️⃣");
            bx += BW + BGAP;
            emojiBtn({bx, (float)by, (float)BW, (float)BH}, texZero, "0️⃣");
        }
        by += BH + BGAP + 3;

        rowLbl("Symbols");
        {
            float bx = (float)BX0;
            textBtn({bx, (float)by, (float)BW, (float)BH}, "(", "( ");
            bx += BW + BGAP;
            textBtn({bx, (float)by, (float)BW, (float)BH}, ")", "  ) ");
            bx += BW + BGAP;
            textBtn({bx, (float)by, (float)BW, (float)BH}, "{", "{ ");
            bx += BW + BGAP;
            textBtn({bx, (float)by, (float)BW, (float)BH}, "}", "} ");
            bx += BW + BGAP;
            textBtn({bx, (float)by, (float)BW, (float)BH}, ";", "; ");
            bx += BW + BGAP;
            textBtn({bx, (float)by, (float)BW, (float)BH}, "[", "[ ");
            bx += BW + BGAP;
            textBtn({bx, (float)by, (float)BW, (float)BH}, "]", "] ");
        }
        by += BH + BGAP + 3;

        rowLbl("Keywords / I/O");
        {
            float bx = (float)BX0;
            emojiBtn({bx, (float)by, (float)BW + 8, (float)BH}, texInput, "🎧 ");
            bx += BW + 8 + BGAP;
            emojiBtn({bx, (float)by, (float)BW + 8, (float)BH}, texPrint, "📢 ");
            bx += BW + 8 + BGAP;
            emojiBtn({bx, (float)by, (float)BW + 8, (float)BH}, texTernary, "❔ ");
        }
        by += BH + BGAP + 3;

        rowLbl("Control flow");
        {
            float bx = (float)BX0;
            textBtn({bx, (float)by, 48, (float)BH}, "if", "if ");
            bx += 48 + BGAP;
            textBtn({bx, (float)by, 48, (float)BH}, "else", " else ");
            bx += 48 + BGAP;
            textBtn({bx, (float)by, 56, (float)BH}, "while", "while ");
            bx += 56 + BGAP;
            textBtn({bx, (float)by, 44, (float)BH}, "for", "for ");
            bx += 44 + BGAP;
            textBtn({bx, (float)by, 62, (float)BH}, "return", "return ");
        }
        by += BH + BGAP + 3;

        rowLbl("Bool literals");
        {
            float bx = (float)BX0;
            textBtn({bx, (float)by, 60, (float)BH}, "true", "true ");
            bx += 60 + BGAP;
            textBtn({bx, (float)by, 60, (float)BH}, "false", "false ");
        }
        by += BH + BGAP + 6;

        {
            Rectangle cb = {(float)BX0, (float)by, 88, 24};
            bool cl = mkBtn(cb, RED);
            int tw = MeasureText("Clear", 12);
            DrawText("Clear", (int)(cb.x + (cb.width - tw) * 0.5f), (int)(cb.y + 6), 12, WHITE);
            if (cl)
            {
                inputText = "";
                tokens.clear();
                syntaxResults.clear();
            }
        }

        // lexer tokens panel
        DrawRectangle(TOK_X, PANEL_Y, TOK_W, PANEL_H, PANEL_BG);
        DrawText("Lexer Tokens", TOK_X + PAD, PANEL_Y + 7, 14, DARKPURPLE);
        DrawLine(TOK_X + PAD, PANEL_Y + HDR_H, TOK_X + TOK_W - PAD, PANEL_Y + HDR_H, PANEL_SEP);
        {
            const int FS = 12, ROW = 20, COL_TYPE_W = 148;
            int ty = PANEL_Y + HDR_H + 5;
            if (tokens.empty())
                DrawText("(no tokens — press ENTER)", TOK_X + PAD, ty, FS, DARKGRAY);
            for (auto &t : tokens)
            {
                if (ty > PANEL_Y + PANEL_H - ROW)
                {
                    DrawText("...", TOK_X + PAD, ty, FS, DARKGRAY);
                    break;
                }
                Color col = RED;
                if (t.type == "DATATYPE")
                    col = BLUE;
                else if (t.type == "IDENTIFIER")
                    col = {140, 0, 50, 255};
                else if (t.type == "NUMBER")
                    col = DARKGREEN;
                else if (t.type == "STRING_LITERAL")
                    col = {80, 40, 0, 255};
                else if (t.type == "CHAR_LITERAL")
                    col = {130, 90, 0, 255};
                else if (t.type == "BOOL_LITERAL")
                    col = {0, 110, 55, 255};
                else if (t.type == "OPERATOR")
                    col = {110, 55, 0, 255};
                else if (t.type == "INC_OP")
                    col = {110, 55, 0, 255};
                else if (t.type == "COMPARISON_OP")
                    col = DARKBLUE;
                else if (t.type == "LOGICAL_OP")
                    col = {90, 0, 130, 255};
                else if (t.type == "TERNARY_OP")
                    col = {160, 75, 0, 255};
                else if (t.type == "KEYWORD")
                    col = {0, 90, 160, 255};
                else if (t.type == "SYMBOL")
                    col = DARKPURPLE;
                string lbl = t.type + " :";
                DrawText(lbl.c_str(), TOK_X + PAD, ty, FS, col);
                int valFs = (t.type == "COMPARISON_OP") ? 14 : FS;
                drawTokVal(t, (float)(TOK_X + PAD + COL_TYPE_W), (float)ty, valFs, col);
                ty += ROW;
            }
        }

        // syntax analysis panel
        DrawRectangle(SYN_X, PANEL_Y, SYN_W, PANEL_H, PANEL_BG);
        DrawText("Syntax Analysis", SYN_X + PAD, PANEL_Y + 7, 14, DARKPURPLE);
        DrawLine(SYN_X + PAD, PANEL_Y + HDR_H, SYN_X + SYN_W - PAD, PANEL_Y + HDR_H, PANEL_SEP);
        {
            const int FS = 12, SFS = 11, ROW = 18;
            int ty = PANEL_Y + HDR_H + 5;
            if (syntaxResults.empty())
                DrawText("(press ENTER to analyse)", SYN_X + PAD, ty, FS, DARKGRAY);
            else
            {
                bool allOk = true;
                for (auto &r : syntaxResults)
                    if (!r.valid)
                    {
                        allOk = false;
                        break;
                    }
                Color bBg = allOk ? Fade(GREEN, 0.20f) : Fade(RED, 0.18f);
                Color bTx = allOk ? DARKGREEN : RED;
                DrawRectangle(SYN_X + PAD, ty, SYN_W - PAD * 2, 22, bBg);
                DrawText(allOk ? "  All statements valid" : "  Syntax errors detected",
                         SYN_X + PAD + 4, ty + 4, FS, bTx);
                ty += 28;
                int idx = 1;
                for (auto &r : syntaxResults)
                {
                    if (ty > PANEL_Y + PANEL_H - 38)
                    {
                        DrawText("...", SYN_X + PAD, ty, FS, DARKGRAY);
                        break;
                    }
                    Color hc = r.valid ? DARKGREEN : RED;
                    string hdr = "Stmt " + to_string(idx++) + ": " + r.rule;
                    DrawText(hdr.c_str(), SYN_X + PAD, ty, FS, hc);
                    ty += ROW;
                    if (r.valid)
                    {
                        DrawRectangle(SYN_X + PAD + 2, ty, 44, 15, Fade(GREEN, 0.26f));
                        DrawText("VALID", SYN_X + PAD + 5, ty + 2, 10, DARKGREEN);
                    }
                    else
                    {
                        DrawRectangle(SYN_X + PAD + 2, ty, 44, 15, Fade(RED, 0.23f));
                        DrawText("ERROR", SYN_X + PAD + 5, ty + 2, 10, RED);
                    }
                    ty += 18;
                    string detail = r.detail;
                    int wrapChars = (SYN_W - PAD * 2 - 6) / 7;
                    while (!detail.empty())
                    {
                        if (ty > PANEL_Y + PANEL_H - 20)
                            break;
                        string ln = detail.substr(0, min((int)detail.size(), wrapChars));
                        if ((int)detail.size() > wrapChars)
                        {
                            size_t sp = ln.rfind(' ');
                            if (sp != string::npos)
                                ln = detail.substr(0, sp);
                        }
                        DrawText(("  " + ln).c_str(), SYN_X + PAD, ty, SFS, r.valid ? DARKGRAY : MAROON);
                        detail = (detail.size() > ln.size()) ? detail.substr(ln.size() + 1) : "";
                        ty += ROW - 3;
                    }
                    DrawLine(SYN_X + PAD, ty + 2, SYN_X + SYN_W - PAD, ty + 2, Fade(DARKPURPLE, 0.12f));
                    ty += 7;
                }
                int footerY = PANEL_Y + PANEL_H - 108;
                DrawLine(SYN_X + PAD, footerY, SYN_X + SYN_W - PAD, footerY, Fade(DARKPURPLE, 0.22f));
                DrawText("Grammar quick-ref:", SYN_X + PAD, footerY + 4, 11, DARKPURPLE);
                const char *refs[] = {
                    "  varDecl  : TYPE id = expr ;",
                    "  assign   : id = expr ;",
                    "  print    : PRT ( expr ) ;",
                    "  input    : INP ( id ) ;",
                    "  func     : TYPE name ( params ) { }",
                    "  if       : if ( expr ) { } else { }",
                    "  while    : while ( expr ) { }",
                    "  for      : for ( init ; cond ; upd ) { }",
                    "  return   : return expr ;",
                    "  call     : id ( args )",
                    "  array    : [ expr , expr , ... ]",
                    "  postfix  : id++ | id--",
                    "  params   : TYPE id , TYPE id ...",
                    "  ternary  : expr ❔ expr : expr",
                    "  ArithOP  : ➕ ➖ ✖ ➗",
                    "  CompOP   : < > <= >= == !=",
                    "  LogOP    : && ⏸",
                    "  AsgnOP   : =",
                    "  TYPE     : 🔢 💯 🔠 🔡 🏁 ⛓",
                    "  Identifier :  ( letter | '_' ) { letter | digit | '_' }",
                    "  charLit    :  '\'' singleChar '\''",
                    "  Int        :  '0'..'9'",
                    "   Float     : {EmoiDigit|Int}{.}{EmoiDigit|Int}",
                    "  StringLit  : '\"' { anyChar } '\"' ",
                    "  BoolLit    : 'true' | 'false'|'0'| '1'|  0️⃣| 1️⃣",
                    "  EmojiDigit :  0️⃣ | 1️⃣ | 2️⃣ | 3️⃣ | 4️⃣ | 5️⃣ | 6️⃣ | 7️⃣ | 8️⃣ | 9️⃣"
                };
                for (int i = 0; i < 9; i++)
                    DrawText(refs[i], SYN_X + PAD, footerY + 18 + i * 11, 10, DARKGRAY);
            }
        }
        EndDrawing();
    }

    if (bg.id != 0)
        UnloadTexture(bg);
    UnloadTexture(texInt);
    UnloadTexture(texPrint);
    UnloadTexture(texInput);
    UnloadTexture(texPlus);
    UnloadTexture(texMinus);
    UnloadTexture(texMul);
    UnloadTexture(texDiv);
    UnloadTexture(texZero);
    UnloadTexture(texOne);
    UnloadTexture(texTwo);
    UnloadTexture(texThree);
    UnloadTexture(texFour);
    UnloadTexture(texFive);
    UnloadTexture(texSix);
    UnloadTexture(texSeven);
    UnloadTexture(texEight);
    UnloadTexture(texNine);
    UnloadTexture(texString);
    UnloadTexture(texChar);
    UnloadTexture(texBool);
    UnloadTexture(texOr);
    UnloadTexture(texArray);
    UnloadTexture(texNot);
    UnloadTexture(texFloat);
    UnloadTexture(texTernary);
    CloseWindow();
    return 0;
}