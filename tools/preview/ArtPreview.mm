// Draws one of the official rices' pictures (rices/art/Pictures.cpp) on a Mac, with Core Graphics:
//
//   art <name|face> <t> <width in pixels> <file.png>
#include "../../rices/art/Pictures.hpp"

#import <CoreGraphics/CoreGraphics.h>
#import <CoreImage/CoreImage.h>
#import <Foundation/Foundation.h>
#import <ImageIO/ImageIO.h>

#include <cstdio>
#include <cstdlib>
#include <map>
#include <string>

namespace art = rmw::art;

namespace
{

class Sheet : public art::Canvas
{
public:
    Sheet(int width, int height, float scale)
        : m_width(width)
        , m_height(height)
        , m_scale(scale)
        , m_context(context())
    {
    }

    void fill(const art::Shape& shape, const art::Paint& paint) override
    {
        CGContextSaveGState(m_context);
        addPath(m_context, shape);
        if (paint.stops.size() == 1)
        {
            setFill(m_context, paint.stops.front().color);
            CGContextFillPath(m_context);
        }
        else
        {
            CGContextClip(m_context);
            std::vector<CGFloat> places;
            std::vector<CGFloat> parts;
            for (const auto& stop : paint.stops)
            {
                places.push_back(stop.at);
                parts.insert(parts.end(), {stop.color.r, stop.color.g, stop.color.b, stop.color.a});
            }
            CGGradientRef gradient = CGGradientCreateWithColorComponents(m_space, parts.data(), places.data(), places.size());
            CGContextDrawLinearGradient(m_context, gradient, CGPointMake(paint.from.x, paint.from.y), CGPointMake(paint.to.x, paint.to.y),
                                        kCGGradientDrawsBeforeStartLocation | kCGGradientDrawsAfterEndLocation);
            CGGradientRelease(gradient);
        }
        CGContextRestoreGState(m_context);
    }

    void shadow(const art::Shape& shape, float blur, art::Color color) override
    {
        CGContextRef layer = context();
        setFill(layer, color);
        addPath(layer, shape);
        CGContextFillPath(layer);
        CGImageRef sharp = CGBitmapContextCreateImage(layer);
        CIImage* soft = [[[CIImage imageWithCGImage:sharp] imageByClampingToExtent] imageByApplyingGaussianBlurWithSigma:blur * m_scale];
        const CGRect all = CGRectMake(0, 0, m_width, m_height);
        CGImageRef result = [[CIContext contextWithOptions:nil] createCGImage:soft fromRect:all];
        CGContextSaveGState(m_context);
        CGContextConcatCTM(m_context, CGAffineTransformInvert(CGContextGetCTM(m_context)));
        CGContextDrawImage(m_context, all, result);
        CGContextRestoreGState(m_context);
        CGImageRelease(result);
        CGImageRelease(sharp);
        CGContextRelease(layer);
    }

    bool save(const char* file) const
    {
        CGImageRef image = CGBitmapContextCreateImage(m_context);
        CGImageDestinationRef out =
            CGImageDestinationCreateWithURL((__bridge CFURLRef)[NSURL fileURLWithPath:@(file)], CFSTR("public.png"), 1, nullptr);
        CGImageDestinationAddImage(out, image, nullptr);
        return CGImageDestinationFinalize(out);
    }

private:
    // y grows down, in the pictures' units.
    CGContextRef context() const
    {
        CGContextRef made = CGBitmapContextCreate(nullptr, m_width, m_height, 8, 0, m_space, kCGImageAlphaPremultipliedLast);
        CGContextTranslateCTM(made, 0, m_height);
        CGContextScaleCTM(made, m_scale, -m_scale);
        return made;
    }

    void setFill(CGContextRef to, art::Color color) const
    {
        const CGFloat parts[] = {color.r, color.g, color.b, color.a};
        CGContextSetFillColorSpace(to, m_space);
        CGContextSetFillColor(to, parts);
    }

    static void addPath(CGContextRef to, const art::Shape& shape)
    {
        if (const auto* const ellipse = std::get_if<art::Ellipse>(&shape))
        {
            CGContextAddEllipseInRect(to, CGRectMake(ellipse->center.x - ellipse->rx, ellipse->center.y - ellipse->ry, 2 * ellipse->rx,
                                                     2 * ellipse->ry));
        }
        else if (const auto* const rect = std::get_if<art::RoundRect>(&shape))
        {
            const float radius = std::min({rect->radius, rect->width / 2, rect->height / 2});
            CGPathRef path = CGPathCreateWithRoundedRect(CGRectMake(rect->x, rect->y, rect->width, rect->height), radius, radius, nullptr);
            CGContextAddPath(to, path);
            CGPathRelease(path);
        }
        else
        {
            const auto& points = std::get<art::Polygon>(shape);
            CGContextMoveToPoint(to, points.front().x, points.front().y);
            for (const auto& point : points)
            {
                CGContextAddLineToPoint(to, point.x, point.y);
            }
            CGContextClosePath(to);
        }
    }

    int m_width;
    int m_height;
    float m_scale;
    CGColorSpaceRef m_space = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
    CGContextRef m_context;
};

} // namespace

int main(int argc, char** argv)
{
    const std::map<std::string, void (*)(art::Canvas&, float)> pictures{
        {"tokyo", art::drawTokyo}, {"diva", art::drawDiva},   {"sakura", art::drawSakura}, {"mocha", art::drawMocha}, {"blink", art::drawBlink},
        {"fjord", art::drawFjord}, {"matcha", art::drawMatcha}, {"ember", art::drawEmber}, {"lilac", art::drawLilac}};
    const std::string name = argc == 5 ? argv[1] : "";
    const auto picture = pictures.find(name);
    if (name != "face" && picture == pictures.end())
    {
        std::fputs("usage: art <name|face> <t> <width in pixels> <file.png>\n", stderr);
        return 2;
    }
    @autoreleasepool
    {
        const int width = std::atoi(argv[3]);
        if (name == "face")
        {
            Sheet sheet(width, width, static_cast<float>(width) / 96);
            art::drawFace(sheet, {0, 0}, 96);
            return sheet.save(argv[4]) ? 0 : 1;
        }
        Sheet sheet(width, width * 9 / 16, static_cast<float>(width) / art::kWide);
        picture->second(sheet, std::strtof(argv[2], nullptr));
        return sheet.save(argv[4]) ? 0 : 1;
    }
}
