using System.Buffers.Binary;
using System.IO.Compression;
using System.Reflection.PortableExecutable;
using System.Security.Cryptography;
using System.Text;

namespace BeoPort.Setup;

/// <summary>
/// Reads the B&amp;O setup beoport.exe (InstallShield 2010, version 16): the PE overlay holds the setup files one after
/// another (name, path, version, size as text, each 0-terminated, then the bytes); among them data1.hdr with the file
/// table and data1.cab/data2.cab with the zlib-compressed files.
/// </summary>
public sealed class InstallShieldCab
{
    public sealed record CabFile(int Index, string Group, string Directory, string Name, long Size);

    private readonly Dictionary<string, byte[]> parts = new(StringComparer.OrdinalIgnoreCase);
    private readonly byte[] hdr;
    private readonly List<(CabFile File, ushort Flags, long Compressed, long Offset, byte[] Md5, int Volume)> entries = [];

    public IReadOnlyList<CabFile> Files => entries.Select(e => e.File).ToList();

    public InstallShieldCab(string setupExe)
    {
        var data = File.ReadAllBytes(setupExe);
        using (var pe = new PEReader(new MemoryStream(data)))
        {
            var last = pe.PEHeaders.SectionHeaders.MaxBy(s => s.PointerToRawData);
            ReadOverlay(data, last.PointerToRawData + last.SizeOfRawData);
        }
        hdr = parts.GetValueOrDefault("data1.hdr") ?? throw new InvalidDataException("No InstallShield setup (data1.hdr missing).");
        ReadHeader();
    }

    private void ReadOverlay(byte[] data, int pos)
    {
        while (pos < data.Length)
        {
            var fields = new string[4];
            for (var i = 0; i < 4; i++)
            {
                var end = Array.IndexOf(data, (byte)0, pos);
                if (end < 0)
                    return;
                fields[i] = Encoding.ASCII.GetString(data, pos, end - pos);
                pos = end + 1;
            }
            if (!long.TryParse(fields[3], out var size))
                return;   // end of the file list (signature follows)
            parts[Path.GetFileName(fields[1])] = data[pos..(pos + (int)size)];
            pos += (int)size;
        }
    }

    private uint U32(int pos) => BinaryPrimitives.ReadUInt32LittleEndian(hdr.AsSpan(pos));

    private string Text(int pos) => Encoding.Latin1.GetString(hdr, pos, Array.IndexOf(hdr, (byte)0, pos) - pos);

    private void ReadHeader()
    {
        if (U32(0) != 0x28635349)
            throw new InvalidDataException("data1.hdr: no ISc( signature.");
        var version = U32(4);
        var major = version >> 24 is 2 or 4 ? (int)(version & 0xFFFF) / 100 : (int)(version >> 12) & 0xF;
        if (major < 6)
            throw new InvalidDataException($"InstallShield version {major} is not supported.");

        var cd = (int)U32(12);
        var fileTable = cd + (int)U32(cd + 0x0C);
        var dirCount = (int)U32(cd + 0x1C);
        var fileCount = (int)U32(cd + 0x28);
        var descriptors = fileTable + (int)U32(cd + 0x2C);
        var dirs = Enumerable.Range(0, dirCount).Select(i => Text(fileTable + (int)U32(fileTable + i * 4))).ToArray();

        // File groups: 71 linked lists (name, descriptor, next); the descriptor holds the first and last file index.
        var groupOf = new Dictionary<int, string>();
        for (var g = 0; g < 71; g++)
        {
            var offset = (int)U32(cd + 0x3E + g * 4);
            while (offset != 0)
            {
                var desc = cd + (int)U32(cd + offset + 4);
                var name = Text(cd + (int)U32(desc));
                for (var k = (int)U32(desc + 0x16); k <= (int)U32(desc + 0x1A); k++)
                    groupOf[k] = name;
                offset = (int)U32(cd + offset + 8);
            }
        }

        for (var i = 0; i < fileCount; i++)
        {
            var p = descriptors + i * 0x57;
            var span = hdr.AsSpan(p);
            var flags = BinaryPrimitives.ReadUInt16LittleEndian(span);
            if ((flags & 8) != 0)
                continue;   // invalid entry
            var expanded = BinaryPrimitives.ReadInt64LittleEndian(span[2..]);
            var compressed = BinaryPrimitives.ReadInt64LittleEndian(span[10..]);
            var offset = BinaryPrimitives.ReadInt64LittleEndian(span[18..]);
            var md5 = span[26..42].ToArray();
            var name = Text(fileTable + (int)BinaryPrimitives.ReadUInt32LittleEndian(span[58..]));
            var dir = dirs[BinaryPrimitives.ReadUInt16LittleEndian(span[62..])];
            var volume = BinaryPrimitives.ReadUInt16LittleEndian(span[85..]);
            if (name.Length > 0)
                entries.Add((new CabFile(i, groupOf.GetValueOrDefault(i, ""), dir, name, expanded), flags, compressed, offset, md5, volume));
        }
    }

    /// <summary>Unpack one file; checks size and MD5.</summary>
    public byte[] Extract(CabFile file)
    {
        var e = entries.First(x => x.File.Index == file.Index);
        var raw = ReadCompressed(e.Volume, e.Offset, e.Compressed);
        if ((e.Flags & 2) != 0)
            Deobfuscate(raw);
        var data = (e.Flags & 4) == 0 ? raw : Inflate(raw);
        if (data.Length != file.Size || !MD5.HashData(data).AsSpan().SequenceEqual(e.Md5))
            throw new InvalidDataException($"{file.Name}: checksum does not match.");
        return data;
    }

    // A file split over two volumes runs to the end of the first and continues at the first file of the next.
    private byte[] ReadCompressed(int volume, long offset, long length)
    {
        var result = new byte[length];
        var done = 0L;
        while (done < length)
        {
            var cab = parts.GetValueOrDefault($"data{volume}.cab") ?? throw new InvalidDataException($"data{volume}.cab missing.");
            var count = (int)Math.Min(length - done, cab.Length - offset);
            Array.Copy(cab, offset, result, done, count);
            done += count;
            volume++;
            if (done < length)
                offset = BinaryPrimitives.ReadInt64LittleEndian((parts.GetValueOrDefault($"data{volume}.cab") ?? [])[36..]);
        }
        return result;
    }

    // Blocks of: 16-bit length, raw deflate data.
    private static byte[] Inflate(byte[] raw)
    {
        using var output = new MemoryStream();
        var pos = 0;
        while (pos < raw.Length)
        {
            int length = BinaryPrimitives.ReadUInt16LittleEndian(raw.AsSpan(pos));
            pos += 2;
            using var deflate = new DeflateStream(new MemoryStream(raw, pos, length), CompressionMode.Decompress);
            deflate.CopyTo(output);
            pos += length;
        }
        return output.ToArray();
    }

    private static void Deobfuscate(byte[] data)
    {
        for (var i = 0; i < data.Length; i++)
        {
            var x = (byte)(data[i] ^ 0xD5);
            data[i] = (byte)((byte)((x >> 2) | (x << 6)) - i % 0x47);
        }
    }
}
