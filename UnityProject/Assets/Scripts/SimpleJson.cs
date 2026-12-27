using System;
using System.Collections.Generic;
using System.Globalization;
using System.Text;

namespace Hoechst
{
    // Small dependency-free JSON reader for public OSM and elevation responses.
    public static class SimpleJson
    {
        public static object Parse(string json) { int i = 0; return ReadValue(json, ref i); }
        static void Skip(string s, ref int i) { while (i < s.Length && char.IsWhiteSpace(s[i])) i++; }
        static object ReadValue(string s, ref int i)
        {
            Skip(s, ref i); if (i >= s.Length) return null;
            char c = s[i];
            if (c == '{') return ReadObject(s, ref i);
            if (c == '[') return ReadArray(s, ref i);
            if (c == '"') return ReadString(s, ref i);
            if (c == 't') { i += 4; return true; }
            if (c == 'f') { i += 5; return false; }
            if (c == 'n') { i += 4; return null; }
            int start = i; while (i < s.Length && "-+0123456789.eE".IndexOf(s[i]) >= 0) i++;
            if (start == i) throw new FormatException("Invalid JSON at " + i);
            return double.Parse(s.Substring(start, i - start), CultureInfo.InvariantCulture);
        }
        static Dictionary<string, object> ReadObject(string s, ref int i)
        {
            var d = new Dictionary<string, object>(); i++;
            while (true) { Skip(s, ref i); if (i >= s.Length) throw new FormatException("Unclosed object"); if (s[i] == '}') { i++; return d; }
                string k = ReadString(s, ref i); Skip(s, ref i); if (s[i++] != ':') throw new FormatException("Expected colon");
                d[k] = ReadValue(s, ref i); Skip(s, ref i); if (s[i] == ',') { i++; continue; } if (s[i] == '}') { i++; return d; } throw new FormatException("Expected comma"); }
        }
        static List<object> ReadArray(string s, ref int i)
        {
            var a = new List<object>(); i++;
            while (true) { Skip(s, ref i); if (i >= s.Length) throw new FormatException("Unclosed array"); if (s[i] == ']') { i++; return a; }
                a.Add(ReadValue(s, ref i)); Skip(s, ref i); if (s[i] == ',') { i++; continue; } if (s[i] == ']') { i++; return a; } throw new FormatException("Expected comma"); }
        }
        static string ReadString(string s, ref int i)
        {
            if (s[i++] != '"') throw new FormatException("Expected string"); var b = new StringBuilder();
            while (i < s.Length) { char c = s[i++]; if (c == '"') return b.ToString(); if (c != '\\') { b.Append(c); continue; }
                if (i >= s.Length) break; c = s[i++]; switch (c) { case '"': case '\\': case '/': b.Append(c); break; case 'b': b.Append('\b'); break; case 'f': b.Append('\f'); break; case 'n': b.Append('\n'); break; case 'r': b.Append('\r'); break; case 't': b.Append('\t'); break; case 'u': b.Append((char)Convert.ToInt32(s.Substring(i, 4), 16)); i += 4; break; default: throw new FormatException("Bad escape"); } }
            throw new FormatException("Unclosed string");
        }
    }
}
