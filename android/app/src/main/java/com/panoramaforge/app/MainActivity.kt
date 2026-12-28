package com.panoramaforge.app

import android.graphics.Bitmap
import android.graphics.BitmapFactory
import android.graphics.Rect
import android.graphics.RectF
import android.net.Uri
import android.os.Bundle
import androidx.activity.ComponentActivity
import androidx.activity.compose.setContent
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.foundation.Canvas
import androidx.compose.foundation.background
import androidx.compose.foundation.gestures.detectDragGestures
import androidx.compose.foundation.verticalScroll
import androidx.compose.foundation.layout.*
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.*
import androidx.compose.runtime.*
import androidx.compose.runtime.getValue
import androidx.compose.runtime.setValue
import androidx.compose.ui.Modifier
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.nativeCanvas
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.unit.IntOffset
import androidx.compose.ui.unit.IntSize
import androidx.compose.ui.unit.dp
import kotlin.math.max
import kotlin.math.min

private class PhotoLayer(
    val uri: Uri,
    val bitmap: Bitmap,
    x: Float,
    y: Float
) {
    var x by mutableFloatStateOf(x)
    var y by mutableFloatStateOf(y)
    var scale by mutableFloatStateOf(1f)
    var rotation by mutableFloatStateOf(0f)
    var cropLeft by mutableFloatStateOf(0f)
    var cropTop by mutableFloatStateOf(0f)
    var cropRight by mutableFloatStateOf(1f)
    var cropBottom by mutableFloatStateOf(1f)
}

class MainActivity : ComponentActivity() {
    private val picker = registerForActivityResult(ActivityResultContracts.OpenMultipleDocuments()) { uris ->
        if (uris.isNotEmpty()) {
            uris.forEach { uri ->
                runCatching { contentResolver.takePersistableUriPermission(uri, android.content.Intent.FLAG_GRANT_READ_URI_PERMISSION) }
            }
            pendingUris = uris
        }
    }
    private var pendingUris by mutableStateOf<List<Uri>>(emptyList())

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        setContent {
            MaterialTheme {
                PanoramaEditor(uris = pendingUris, onImport = { picker.launch(arrayOf("image/*")) })
            }
        }
    }
}

@OptIn(ExperimentalMaterial3Api::class)
@Composable
private fun PanoramaEditor(uris: List<Uri>, onImport: () -> Unit) {
    val context = LocalContext.current
    val layers = remember { mutableStateListOf<PhotoLayer>() }
    var selected by remember { mutableIntStateOf(-1) }
    var layout by remember { mutableStateOf("Horizontal") }
    var status by remember { mutableStateOf("Import at least two photos to start.") }

    LaunchedEffect(uris) {
        val newUris = uris.filter { uri -> layers.none { it.uri == uri } }
        newUris.forEach { uri ->
            runCatching {
                val bounds = BitmapFactory.Options().apply { inJustDecodeBounds = true }
                context.contentResolver.openInputStream(uri)?.use { BitmapFactory.decodeStream(it, null, bounds) }
                var sample = 1
                while (bounds.outWidth / sample > 2400 || bounds.outHeight / sample > 2400) sample *= 2
                val bitmap = BitmapFactory.Options().run { inSampleSize = sample; inPreferredConfig = Bitmap.Config.ARGB_8888; this }
                val decoded = context.contentResolver.openInputStream(uri)?.use { BitmapFactory.decodeStream(it, null, bitmap) }
                requireNotNull(decoded) { "Cannot read the image" }
                val index = layers.size
                val x = if (layout == "Vertical") 0f else index * 110f
                val y = if (layout == "Vertical") index * 110f else 0f
                layers.add(PhotoLayer(uri, decoded, x, y))
                selected = layers.lastIndex
            }.onFailure { status = "Import error: ${it.message ?: "invalid file"}" }
        }
        if (newUris.isNotEmpty() && layers.isNotEmpty()) status = "${layers.size} photos loaded. Drag the selected image to position it."
    }

    val current = layers.getOrNull(selected)
    Scaffold(topBar = { TopAppBar(title = { Text("Panorama Forge") }, actions = {
        TextButton(onClick = onImport) { Text("Add photos") }
    }) }) { padding ->
        Column(Modifier.fillMaxSize().padding(padding).padding(horizontal = 12.dp).verticalScroll(rememberScrollState()), verticalArrangement = Arrangement.spacedBy(8.dp)) {
            Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(6.dp)) {
                listOf("Horizontal", "Vertical", "Mixed").forEach { mode ->
                    FilterChip(selected = layout == mode, onClick = {
                        layout = mode
                        layers.forEachIndexed { index, layer ->
                            if (mode == "Horizontal") { layer.x = index * 110f; layer.y = 0f }
                            if (mode == "Vertical") { layer.x = 0f; layer.y = index * 110f }
                        }
                    }, label = { Text(mode) })
                }
            }
            Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(6.dp)) {
                Button(onClick = onImport) { Text("Import") }
                OutlinedButton(onClick = { if (selected > 0) selected-- }) { Text("◀") }
                OutlinedButton(onClick = { if (selected < layers.lastIndex) selected++ }) { Text("▶") }
                OutlinedButton(onClick = { if (current != null) { current.x = 0f; current.y = 0f; current.scale = 1f; current.rotation = 0f; current.cropLeft=0f; current.cropTop=0f; current.cropRight=1f; current.cropBottom=1f } }) { Text("Reset") }
            }
            Canvas(
                modifier = Modifier.fillMaxWidth().height(360.dp).background(Color(0xFF20252B), RoundedCornerShape(10.dp))
                    .pointerInput(selected, layers.size) {
                        detectDragGestures { change, drag ->
                            change.consume()
                            layers.getOrNull(selected)?.let { it.x += drag.x / 2f; it.y += drag.y / 2f }
                        }
                    }
            ) {
                val native = drawContext.canvas.nativeCanvas
                val save = native.save()
                native.drawColor(android.graphics.Color.rgb(32, 37, 43))
                val centerX = size.width / 2f
                val centerY = size.height / 2f
                val paint = android.graphics.Paint(android.graphics.Paint.ANTI_ALIAS_FLAG or android.graphics.Paint.FILTER_BITMAP_FLAG)
                // The preview uses a common scale and keeps source pixels untouched.
                val baseScale = min(size.width / 1100f, size.height / 700f).coerceAtLeast(0.05f)
                layers.forEachIndexed { index, layer ->
                    if (index != selected) paint.alpha = 210 else paint.alpha = 255
                    val displayScale = min(320f / max(layer.bitmap.width, layer.bitmap.height), 1f) * baseScale * layer.scale
                    val w = layer.bitmap.width * displayScale
                    val h = layer.bitmap.height * displayScale
                    val left = centerX + layer.x * baseScale - w / 2f
                    val top = centerY + layer.y * baseScale - h / 2f
                    val src = Rect(
                        (layer.cropLeft * layer.bitmap.width).toInt().coerceIn(0, layer.bitmap.width - 1),
                        (layer.cropTop * layer.bitmap.height).toInt().coerceIn(0, layer.bitmap.height - 1),
                        (layer.cropRight * layer.bitmap.width).toInt().coerceIn(1, layer.bitmap.width),
                        (layer.cropBottom * layer.bitmap.height).toInt().coerceIn(1, layer.bitmap.height)
                    )
                    val dst = RectF(left, top, left + w, top + h)
                    val layerSave = native.save()
                    native.rotate(layer.rotation, centerX + layer.x * baseScale, centerY + layer.y * baseScale)
                    native.drawBitmap(layer.bitmap, src, dst, paint)
                    if (index == selected) {
                        val border = android.graphics.Paint().apply { color = android.graphics.Color.YELLOW; style = android.graphics.Paint.Style.STROKE; strokeWidth = 2f }
                        native.drawRect(dst, border)
                    }
                    native.restoreToCount(layerSave)
                }
                native.restoreToCount(save)
            }
            Text(status, style = MaterialTheme.typography.bodySmall, color = MaterialTheme.colorScheme.onSurfaceVariant)
            if (current != null) {
                Text("Image ${selected + 1}/${layers.size} · ${current.bitmap.width} × ${current.bitmap.height}", style = MaterialTheme.typography.titleSmall)
                ControlSlider("Offset X", current.x, -1000f, 1000f) { current.x = it }
                ControlSlider("Offset Y", current.y, -1000f, 1000f) { current.y = it }
                ControlSlider("Scale", current.scale, 0.25f, 3f) { current.scale = it }
                ControlSlider("Rotation", current.rotation, -30f, 30f) { current.rotation = it }
                Text("Image crop", style = MaterialTheme.typography.titleSmall)
                ControlSlider("Left", current.cropLeft, 0f, (current.cropRight - 0.05f).coerceAtLeast(0f)) { current.cropLeft = it }
                ControlSlider("Right", current.cropRight, (current.cropLeft + 0.05f).coerceAtMost(1f), 1f) { current.cropRight = it }
                ControlSlider("Top", current.cropTop, 0f, (current.cropBottom - 0.05f).coerceAtLeast(0f)) { current.cropTop = it }
                ControlSlider("Bottom", current.cropBottom, (current.cropTop + 0.05f).coerceAtMost(1f), 1f) { current.cropBottom = it }
            } else {
                Text("Composition area", style = MaterialTheme.typography.titleMedium)
                Text("Tap Import to add photos.")
            }
        }
    }
}

@Composable
private fun ControlSlider(label: String, value: Float, min: Float, max: Float, onChange: (Float) -> Unit) {
    Column(verticalArrangement = Arrangement.spacedBy(0.dp)) {
        Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.SpaceBetween) {
            Text(label, style = MaterialTheme.typography.labelMedium)
            Text("${"%.2f".format(value)}", style = MaterialTheme.typography.labelSmall)
        }
        Slider(value = value.coerceIn(min, max), onValueChange = onChange, valueRange = min..max)
    }
}
