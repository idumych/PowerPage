/*
 * Copyright 2026, Ian Dumych, idumych@gmail.com.
 * SPDX-License-Identifier: MIT
 */

// Clean-room: PowerPage's own format; no Xournal++ code was read.

#include "CanvasClipboard.h"

#include <cstring>


namespace pp {


static const char kMagic[] = "PPEL1";


namespace {

class Writer {
public:
	template<typename T>
	void Put(T value)
	{
		fBytes.append((const char*)&value, sizeof(value));
	}

	void PutString(const std::string& text)
	{
		Put((uint32_t)text.size());
		fBytes += text;
	}

	void PutFloats(const std::vector<float>& values)
	{
		Put((uint32_t)values.size());
		fBytes.append((const char*)values.data(),
			values.size() * sizeof(float));
	}

	std::string fBytes;
};


class Reader {
public:
	Reader(const std::string& bytes) : fBytes(bytes), fOffset(0), fOk(true) {}

	template<typename T>
	T Get()
	{
		T value = T();
		if (!_Have(sizeof(T)))
			return value;
		memcpy(&value, fBytes.data() + fOffset, sizeof(T));
		fOffset += sizeof(T);
		return value;
	}

	std::string GetString()
	{
		uint32_t length = Get<uint32_t>();
		if (!_Have(length))
			return std::string();
		std::string text = fBytes.substr(fOffset, length);
		fOffset += length;
		return text;
	}

	std::vector<float> GetFloats()
	{
		uint32_t count = Get<uint32_t>();
		std::vector<float> values;
		if (!_Have((size_t)count * sizeof(float)))
			return values;
		values.resize(count);
		memcpy(values.data(), fBytes.data() + fOffset, count * sizeof(float));
		fOffset += count * sizeof(float);
		return values;
	}

	bool Ok() const { return fOk; }
	bool AtEnd() const { return fOffset == fBytes.size(); }

private:
	bool _Have(size_t size)
	{
		if (!fOk || fBytes.size() - fOffset < size) {
			fOk = false;
			return false;
		}
		return true;
	}

	const std::string& fBytes;
	size_t fOffset;
	bool fOk;
};

}	// namespace


std::string
FlattenElements(const std::vector<Element>& elements)
{
	Writer writer;
	writer.fBytes = kMagic;
	writer.Put((uint32_t)elements.size());
	for (const Element& element : elements) {
		writer.Put((uint8_t)element.index());
		if (const Stroke* stroke = std::get_if<Stroke>(&element)) {
			writer.Put((uint8_t)stroke->tool);
			writer.Put(stroke->color);
			writer.Put(stroke->width);
			writer.Put((uint8_t)stroke->style);
			writer.Put((uint8_t)stroke->cap);
			writer.Put(stroke->fillAlpha);
			std::vector<float> xy;
			for (const PointF& point : stroke->points) {
				xy.push_back(point.x);
				xy.push_back(point.y);
			}
			writer.PutFloats(xy);
			writer.PutFloats(stroke->widths);
		} else if (const TextElement* text
				= std::get_if<TextElement>(&element)) {
			writer.PutString(text->text);
			writer.PutString(text->font);
			writer.Put(text->size);
			writer.Put(text->origin.x);
			writer.Put(text->origin.y);
			writer.Put(text->color);
		} else if (const ImageElement* image
				= std::get_if<ImageElement>(&element)) {
			writer.Put(image->rect.left);
			writer.Put(image->rect.top);
			writer.Put(image->rect.right);
			writer.Put(image->rect.bottom);
			writer.PutString(image->png);
		}
	}
	return writer.fBytes;
}


bool
UnflattenElements(const std::string& bytes, std::vector<Element>* _elements)
{
	size_t magicLength = strlen(kMagic);
	if (bytes.compare(0, magicLength, kMagic) != 0)
		return false;
	Reader reader(bytes);
	for (size_t i = 0; i < magicLength; i++)
		reader.Get<char>();
	uint32_t count = reader.Get<uint32_t>();
	std::vector<Element> elements;
	for (uint32_t i = 0; i < count && reader.Ok(); i++) {
		uint8_t kind = reader.Get<uint8_t>();
		if (kind == 0) {
			Stroke stroke;
			uint8_t tool = reader.Get<uint8_t>();
			stroke.color = reader.Get<uint32_t>();
			stroke.width = reader.Get<float>();
			uint8_t style = reader.Get<uint8_t>();
			uint8_t cap = reader.Get<uint8_t>();
			stroke.fillAlpha = reader.Get<uint8_t>();
			std::vector<float> xy = reader.GetFloats();
			stroke.widths = reader.GetFloats();
			if (tool > kStrokeWhiteout || style > kLineDashDot
				|| cap > kCapSquare || xy.size() % 2 != 0 || xy.size() < 4
				|| (!stroke.widths.empty()
					&& stroke.widths.size() != xy.size() / 2 - 1))
				return false;
			stroke.tool = (StrokeTool)tool;
			stroke.style = (LineStyle)style;
			stroke.cap = (CapStyle)cap;
			for (size_t j = 0; j < xy.size(); j += 2)
				stroke.points.push_back(PointF{xy[j], xy[j + 1]});
			elements.push_back(stroke);
		} else if (kind == 1) {
			TextElement text;
			text.text = reader.GetString();
			text.font = reader.GetString();
			text.size = reader.Get<float>();
			text.origin.x = reader.Get<float>();
			text.origin.y = reader.Get<float>();
			text.color = reader.Get<uint32_t>();
			elements.push_back(text);
		} else if (kind == 2) {
			ImageElement image;
			image.rect.left = reader.Get<float>();
			image.rect.top = reader.Get<float>();
			image.rect.right = reader.Get<float>();
			image.rect.bottom = reader.Get<float>();
			image.png = reader.GetString();
			elements.push_back(image);
		} else
			return false;
	}
	if (!reader.Ok() || !reader.AtEnd())
		return false;
	_elements->insert(_elements->end(), elements.begin(), elements.end());
	return true;
}


}	// namespace pp
