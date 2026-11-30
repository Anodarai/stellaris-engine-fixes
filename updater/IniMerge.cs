using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Text;

internal static class IniMerge
{
    private sealed class Section
    {
        internal readonly string Heading;
        internal readonly Dictionary<string, string> Keys =
            new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase);
        internal int InsertAt;

        internal Section(string heading) { Heading = heading; }
    }

    private static Dictionary<string, Section> Sections(string[] lines)
    {
        var result = new Dictionary<string, Section>(StringComparer.OrdinalIgnoreCase);
        Section section = null;
        bool firstOccurrence = false;
        for (int i = 0; i < lines.Length; i++)
        {
            string line = lines[i].Trim();
            if (i == 0)
            {
                line = line.TrimStart('\ufeff');
                if (line.StartsWith("\u00ef\u00bb\u00bf", StringComparison.Ordinal))
                    line = line.Substring(3);
                line = line.TrimStart();
            }
            if (line.Length == 0 || line[0] == ';' || line[0] == '#')
                continue;
            if (line[0] == '[')
            {
                int end = line.IndexOf(']');
                section = null;
                if (end < 0)
                    continue;
                string name = line.Substring(1, end - 1).Trim();
                firstOccurrence = !result.TryGetValue(name, out section);
                if (firstOccurrence)
                {
                    section = new Section(line.Substring(0, end + 1)) { InsertAt = i + 1 };
                    result.Add(name, section);
                }
                continue;
            }
            int equals = line.IndexOf('=');
            if (section == null || equals <= 0)
                continue;
            string key = line.Substring(0, equals).Trim();
            if (!section.Keys.ContainsKey(key))
                section.Keys.Add(key, lines[i].TrimEnd('\r', '\n'));
            if (firstOccurrence)
                section.InsertAt = i + 1;
        }
        return result;
    }

    private static string[] Lines(string text)
    {
        var lines = new List<string>();
        using (var reader = new StringReader(text))
        {
            int start = 0;
            string line;
            while ((line = reader.ReadLine()) != null)
            {
                int end = start + line.Length;
                if (end < text.Length && text[end] == '\r') end++;
                if (end < text.Length && text[end] == '\n') end++;
                lines.Add(text.Substring(start, end - start));
                start = end;
            }
        }
        return lines.ToArray();
    }

    internal static byte[] AddMissing(byte[] installed, byte[] defaults)
    {
        // Preserve byte-for-byte ANSI and UTF-8 text. The bundled defaults use ASCII.
        Encoding encoding = Encoding.GetEncoding(28591);
        if (installed != null && installed.Length >= 2 && installed[0] == 0xff && installed[1] == 0xfe)
            encoding = Encoding.Unicode;
        else if (installed != null && installed.Length >= 2 && installed[0] == 0xfe && installed[1] == 0xff)
            encoding = Encoding.BigEndianUnicode;
        string[] defaultLines = Lines(new UTF8Encoding(false, true).GetString(defaults));
        var need = Sections(defaultLines);
        if (!need.Values.Any(section => section.Keys.Count != 0))
            throw new InvalidDataException("The release INI contains no settings.");
        if (installed == null)
            return defaults;
        string contents = encoding.GetString(installed);
        string[] existingLines = Lines(contents);
        var have = Sections(existingLines);
        string newline = contents.Contains("\r\n") ? "\r\n" : contents.Contains("\n") ? "\n" :
                         contents.Contains("\r") ? "\r" : "\r\n";
        var insert = new Dictionary<int, StringBuilder>();
        var append = new StringBuilder();
        foreach (var pair in need)
        {
            Section current;
            bool exists = have.TryGetValue(pair.Key, out current);
            var missing = pair.Value.Keys.Where(key => !exists || !current.Keys.ContainsKey(key.Key)).ToArray();
            if (missing.Length == 0)
                continue;
            StringBuilder block = append;
            if (!exists)
            {
                append.Append(newline).Append(pair.Value.Heading).Append(newline);
            }
            else if (!insert.TryGetValue(current.InsertAt, out block))
            {
                block = new StringBuilder();
                insert.Add(current.InsertAt, block);
            }
            foreach (var key in missing)
                block.Append(key.Value).Append(newline);
        }
        if (insert.Count == 0 && append.Length == 0)
            return installed;

        var output = new StringBuilder(contents.Length);
        for (int i = 0; i <= existingLines.Length; i++)
        {
            StringBuilder block;
            if (insert.TryGetValue(i, out block))
            {
                if (output.Length != 0 && output[output.Length - 1] != '\r' && output[output.Length - 1] != '\n')
                    output.Append(newline);
                output.Append(block);
            }
            if (i < existingLines.Length)
                output.Append(existingLines[i]);
        }
        return encoding.GetBytes(output.Append(append).ToString());
    }
}
