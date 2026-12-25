#include "texture.h"
#include <algorithm>
#include <array>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <vector>

namespace {
    using Bytes = std::vector<std::uint8_t>;
    constexpr auto file = "tga-loader-fixture.tga";

    void check(bool ok, const char* reason) {
        if (!ok) throw std::runtime_error(reason);
    }

    // 手工构造字节流。读写器若犯了同一种错误，简单的写入再回读会把它掩盖掉。
    Bytes header(unsigned w, unsigned h, unsigned type, unsigned bits, unsigned origin = 0x20) {
        Bytes bytes(18);
        bytes[2] = static_cast<std::uint8_t>(type);
        bytes[12] = static_cast<std::uint8_t>(w);
        bytes[13] = static_cast<std::uint8_t>(w >> 8);
        bytes[14] = static_cast<std::uint8_t>(h);
        bytes[15] = static_cast<std::uint8_t>(h >> 8);
        bytes[16] = static_cast<std::uint8_t>(bits);
        bytes[17] = static_cast<std::uint8_t>(origin);
        return bytes;
    }

    void write(Bytes bytes, const Bytes& body = {}) {
        bytes.insert(bytes.end(), body.begin(), body.end());
        std::ofstream out(file, std::ios::binary);
        out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
        out.close();
        check(out.good(), "writing TGA fixture");
    }

    void check_origins() {
        for (const unsigned origin : {0x00, 0x10, 0x20, 0x30}) {
            auto h = header(3, 3, 3, 8, origin);
            h[0] = 2;
            Bytes payload{42, 43}; // ID 的两个字节不能被当作像素。
            for (int y = 0; y < 3; ++y)
                for (int x = 0; x < 3; ++x)
                    payload.push_back(static_cast<std::uint8_t>(
                        ((origin & 0x20) ? y : 2 - y) * 3 + ((origin & 0x10) ? 2 - x : x)));
            write(h, payload);
            TGAImage gray;
            check(gray.read_tga_file(file, 9) && gray.width() == 3 && gray.height() == 3 &&
                  gray.bytespp() == 1, "grayscale TGA with ID");
            for (int i = 0; i < 9; ++i)
                check(gray.get(i % 3, i / 3)[0] == i, "image orientation");
        }
        write(header(2, 2, 11, 8), {0x82, 67, 0, 98});
        TGAImage image;
        check(image.read_tga_file(file) && image.get(0, 1)[0] == 67 && image.get(1, 1)[0] == 98,
              "grayscale run across rows");
        write(header(4, 1, 10, 24), {0x81, 1, 2, 3, 1, 4, 5, 6, 7, 8, 9});
        check(image.read_tga_file(file) && image.get(1, 0)[2] == 3 && image.get(2, 0)[0] == 4 &&
              image.get(3, 0)[2] == 9, "mixed run and raw packets");
    }

    void check_boundary() {
        // 每个原样包有 513 字节，包内容跨越 64 KiB 读取边界，末尾不足整块。
        Bytes expected, packets;
        for (int y = 0; y < 130; ++y) {
            packets.push_back(127);
            for (int x = 0; x < 128 * 4; ++x) {
                const auto b = static_cast<std::uint8_t>(x + 3 * y);
                packets.push_back(b);
                expected.push_back(b);
            }
        }
        const auto h = header(128, 130, 10, 32, 0x28);
        write(h, packets);
        TGAImage image;
        check(image.read_tga_file(file, expected.size()) && image.bytespp() == 4 &&
              std::ranges::equal(image.pixels(), expected), "packet split across reads");
        packets.pop_back();
        write(h, packets);
        check(!image.read_tga_file(file) && std::ranges::equal(image.pixels(), expected),
              "truncated final packet changed previous pixels");
        // 256 个 256 字节包恰好填满第一块，下一次先读包头，再读重复像素。
        Bytes exact;
        for (int i = 0; i < 256; ++i) {
            exact.push_back(84);
            exact.insert(exact.end(), 255, 255);
        }
        exact.insert(exact.end(), {0xff, 5, 7, 9});
        write(header(256 * 85 + 128, 1, 10, 24), exact);
        check(image.read_tga_file(file) && image.get(256 * 85 - 1, 0)[2] == 255 &&
              image.get(256 * 85 + 127, 0)[2] == 9, "run after aligned block");
    }

    void check_errors() {
        TGAImage image;
        Texture texture;
        write(header(1, 1, 2, 24), {0, 0, 255});
        check(image.read_tga_file(file) && texture.load(file), "reference pixel");
        check(!image.read_tga_file(file, 2) && !texture.load(file, 2), "limit below decoded size");
        const auto reject = [&](const Bytes& h, const Bytes& body = {}) {
            write(h, body);
            check(!image.read_tga_file(file) && image.width() == 1 && image.height() == 1 &&
                  image.bytespp() == 3 && image.get(0, 0)[2] == 255, "bad TGA modified image");
            check(!texture.load(file) && texture.valid() && texture.pixel_bytes() == 3 &&
                  texture.sample({}) == vec3{1, 0, 0}, "bad reload invalidated texture");
        };
        reject({1, 2});
        reject(header(0, 1, 2, 24));
        reject(header(1, 1, 2, 8), {33});
        reject(header(1, 1, 3, 24), {33, 44, 55});
        reject(header(1, 1, 1, 8), {0});
        reject(header(1, 1, 3, 8, 0x40), {33});
        auto h = header(1, 1, 2, 24);
        h[1] = 1;
        reject(h, {1, 2, 3});
        h[1] = 0;
        h[0] = 5;
        reject(h, {1, 2, 3});
        reject(header(65535, 65535, 10, 32), {0xff, 1, 2, 3, 4});
        reject(header(1, 1, 2, 32), {1, 2, 3});
        reject(header(1, 1, 10, 24), {0x81, 1, 2, 3});         // 重复包越界
        reject(header(1, 1, 10, 24), {1, 1, 2, 3, 4, 5, 6});  // 原样包越界
        reject(header(2, 1, 10, 24), {1, 1, 2, 3});            // 原样包截断
        reject(header(2, 1, 10, 24), {0, 1, 2, 3, 0x80, 4});  // 第二个重复包截断
        reject(header(2, 1, 10, 24), {0, 1, 2, 3});            // 缺第二个包头
        // 即使保留完整的 2.0 尾部和扩展区，也不能用后面的元数据补全像素。
        constexpr char signature[] = "TRUEVISION-XFILE.";
        Bytes footer(8, 0);
        footer.insert(footer.end(), signature, signature + sizeof(signature));
        Bytes truncated{1, 1, 2, 3};
        truncated.insert(truncated.end(), footer.begin(), footer.end());
        reject(header(2, 1, 10, 24), truncated);
        reject(header(2, 1, 2, 24), truncated);
        footer[0] = 22; // 18 字节文件头和 4 字节数据后是扩展区。
        Bytes extension{1, 1, 2, 3, 0, 0, 0, 0};
        extension.insert(extension.end(), footer.begin(), footer.end());
        reject(header(2, 1, 10, 24), extension);
        Texture fresh;
        check(!fresh.load(file) && !fresh.valid() && fresh.pixel_bytes() == 0, "partial first load");
        write(header(1, 1, 2, 32), {255, 0, 0, 42});
        check(fresh.load(file) && fresh.valid() && fresh.pixel_bytes() == 4 &&
              fresh.sample({}) == vec3{0, 0, 1}, "retry after failure");
    }

    void check_image_storage() {
        const TGAColor color{7, 13, 59, 249};
        const TGAImage image(3, 5, TGAImage::RGBA, color);
        check(image.get(2, 4) == color, "initial color");
        check(!TGAImage{}.write_tga_file(file) &&
              !TGAImage(65536, 1, TGAImage::GRAYSCALE).write_tga_file(file), "invalid output header");
        for (const auto& dims : {std::array{1, 1, 2}, std::array{0, 1, 1}, std::array{1, -1, 3}}) {
            try {
                TGAImage invalid(dims[0], dims[1], dims[2]);
                throw std::runtime_error("invalid storage accepted");
            } catch (const std::invalid_argument&) {}
        }
    }
}

int main() try {
    check_origins();
    check_boundary();
    check_errors();
    check_image_storage();
    return 0;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
